// Hidden doors (decided 2026-12-10, a generic capability first asked for by Dungeon-Crawler): a fixed wall piece of the
// map that hides a passage. A character presses the one interaction key (F) next to it, channels, and the wall rolls to
// one side so the passage is free. Port of the Rust `retreat_module_hidden_doors`.
//
// - Doors are game data (HiddenDoorsConfig::doors, default none): each names a map piece (`piece`, the name the arena
//   map gives it; its entity is `arena/<piece>`, the rule of the arena module's piece_entity_name, mirrored by
//   piece_entity_name here because modules never depend on each other). The piece must be a fixed PhysicsBody with a
//   cuboid shape; it is never moved.
// - Shared state: one bodyless entity per door, `hidden_door_<piece>` (door_entity_name), with HiddenDoorState (open
//   flag, roll progress in ticks, how often it opened: a few bytes, sent only while it changes), a NetPose at the
//   piece's middle and NetZoneWide, so every client in that piece's area gets it however far. Spawned where the game is
//   decided once the piece exists (the map was loaded).
// - Reach: a door can be used while the character's feet are within HiddenDoor::reach horizontal metres of the piece's
//   footprint (its box seen from above; 0 when touching it) and at a height between `reach` below the piece's bottom
//   and its top (pure distance_to_piece). The nearest closed door in reach is used (ties by piece name).
// - Using one (`door.use`, action `door_use` on F, a player request routed like `loot.use`): starts the contract's
//   Channel with ChannelAction::OpenDoor for HiddenDoor::channel_seconds (0: opens at the press). Pressing again
//   cancels. Dying, a hit that takes points, an attack, moving more than cancel_move_metres, leaving reach or the door
//   being opened by someone else cancels it with a ChannelNotice and no effect. Only where the game is decided does it
//   complete or cancel; every machine counts the bar down. F is shared with other modules (portals, loot): with no
//   closed door of its own in reach, or while the body channels another module's action, `door.use` does nothing,
//   without an error or a notice.
// - Opening (the completed channel, or `door.open_now`): the door's state turns open and `opened` rises. On every
//   machine, from that shared state, the piece gets the engine's Intangible (removed again when closed): an intangible
//   fixed body is met by no moving body and every cast skips it, so characters walk through and shots fly through.
// - The roll (render only, derived every frame from shared state): HiddenDoorState::roll_ticks counts from 0 to
//   HiddenDoor::roll_seconds in ticks on every machine after opening. The piece's own drawing is hidden (HideVisuals)
//   and a local look entity `hidden_door_<piece>/look` (door_look_name) is drawn instead: it moves along
//   roll_direction by roll_distance, eased (smoothstep), turning about the horizontal axis perpendicular to the
//   direction by distance / radius (half the piece's height), a rolling motion (pure roll_pose). The look is a dirt
//   brown box the size of the piece, or the game's glTF `model`. While closed the look is hidden and the piece draws as
//   the map made it.
// - Reset: the contract's DungeonReset for the area holding the piece's middle (MapAreas::at) closes the door again.
// - Sound: HiddenDoorsConfig::open_sound (default empty: silent) is heard at the piece when `opened` rises (id
//   `hidden_door/<piece>/<opened>`; the first sight of a door is silent).
//
// Commands: `door.use`; `door.open_now <door>` and `door.close_now <door>` (`<door>` is the piece name; for scripts and
// the server, routed to the server; clients may send them only with HiddenDoorsConfig::test_commands);
// `assert.door <door> <open|closed>` and `assert.door_rolled <door> <fraction>` (the roll has reached at least that
// fraction, 0 to 1) on this machine's shared state.
//
// Differences from the Rust module (C++ has no change detection): the door entities are looked for every tick, and a
// piece that is not a cuboid is reported once.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_coresdk_math/quat.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_hidden_doors {

using coresdk_math::Vec3;

// One hidden door (game data).
struct HiddenDoor {
    // The map piece's name (its entity is `arena/<piece>`); also the door's id in commands.
    std::string piece;
    // How near the feet must be to the piece's footprint (horizontal metres, more than 0).
    float reach = 1.5F;
    // How long opening is channeled (0: at the press).
    float channel_seconds = 0.0F;
    // Which way the wall rolls (world, horizontal, unit length).
    Vec3 roll_direction{1.0F, 0.0F, 0.0F};
    // How far it rolls (metres, 0 or more).
    float roll_distance = 0.0F;
    // How long the roll takes (0: at once).
    float roll_seconds = 0.0F;
    [[nodiscard]] bool operator==(const HiddenDoor&) const = default;
};

// Hidden doors of the game (insert before installing the module; the default has no doors).
struct HiddenDoorsConfig {
    std::vector<HiddenDoor> doors;
    // How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    float cancel_move_metres = 0.3F;
    // A door opening, heard at the piece (empty: silent).
    std::optional<gameplay_api::SoundCue> open_sound{};
    // A glTF model path in the game's assets drawn for the rolling wall (empty: a dirt brown box the size of the
    // piece).
    std::optional<std::string> model{};
    // Clients may send `door.open_now` / `door.close_now` (off; a testbed turns it on).
    bool test_commands = false;

    // The door of `piece`, nullptr when none is configured.
    [[nodiscard]] const HiddenDoor* door(std::string_view piece) const;
    // Every problem, each naming the field (empty when valid).
    [[nodiscard]] std::vector<std::string> problems() const;
    [[nodiscard]] bool operator==(const HiddenDoorsConfig&) const = default;
};

// One door's shared state (on the bodyless entity `hidden_door_<piece>`).
struct HiddenDoorState {
    // The map piece's name (the door's id).
    std::string piece;
    // Open: the piece is pass-through and drawn rolled aside.
    bool open = false;
    // Ticks of the roll done since it opened (counts up to the roll's ticks, then stays).
    std::uint32_t roll_ticks = 0;
    // How many times it opened (sound ids).
    std::uint32_t opened = 0;

    static constexpr engine_api::NetStateInfo net{.id = "hidden_doors.door"};
    static void net_fields(auto& self, auto&& field) {
        field("piece", self.piece);
        field("open", self.open);
        field("roll_ticks", self.roll_ticks);
        field("opened", self.opened);
    }
    [[nodiscard]] bool operator==(const HiddenDoorState&) const = default;
};

// The entity name of a map piece made by the arena module (`arena/<piece>`).
[[nodiscard]] std::string piece_entity_name(std::string_view piece);
// The shared door entity's name: `hidden_door_<piece>`.
[[nodiscard]] std::string door_entity_name(std::string_view piece);
// The local look entity's name (the rolling wall drawn while open): `hidden_door_<piece>/look`.
[[nodiscard]] std::string door_look_name(std::string_view piece);

// How far `feet` are from the piece's footprint (horizontal metres, 0 on or above it), or empty when the feet are not
// between `reach` below the piece's bottom and its top. `piece` is the piece's transform (its middle), `half_extents`
// half its box. Pure.
[[nodiscard]] std::optional<float> distance_to_piece(const engine_api::Transform& piece, Vec3 half_extents, Vec3 feet,
                                                     float reach);

// Where the rolling look is relative to the piece: an offset and a rotation.
struct RollPose {
    // From the piece's middle, world metres.
    Vec3 offset{};
    // The horizontal axis it turns about (`up x direction`), unit length.
    Vec3 axis{1.0F, 0.0F, 0.0F};
    // Radians turned about `axis` (positive rolls forward along the direction).
    float angle = 0.0F;

    [[nodiscard]] coresdk_math::Quat rotation() const;
    [[nodiscard]] bool operator==(const RollPose&) const = default;
};

// The roll at `fraction` (0 closed to 1 done; clamped) of a wall rolling `distance` metres along the horizontal unit
// `direction`, as a wheel of `radius`: eased with smoothstep, the turn is the distance covered over the radius (0 for a
// radius of 0). Pure.
[[nodiscard]] RollPose roll_pose(float fraction, Vec3 direction, float distance, float radius);

// Installs the module (the manifest's `plugin`). Throws FatalError on an invalid HiddenDoorsConfig.
void install_hidden_doors(engine_api::App& app);

}  // namespace retreat::modules_hidden_doors
