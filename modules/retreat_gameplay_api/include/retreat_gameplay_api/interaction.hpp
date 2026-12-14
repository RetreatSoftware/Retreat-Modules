// Timed world interactions, the "channel" (port of `interaction.rs`).
//
// The flow: the player stands in an object's reach, presses the one interaction key (F), a Channel starts on the body
// and a progress bar shows; the effect applies only when the channel completes. Any interruption
// (channel_interruption) ends it with no effect.
//
//   Channel (shared, on a body)        the module that owns the object (entry portals, extraction portals, world loot,
//                                      hidden doors)                  crawler HUD (the bar), the owning module
//   ChannelNotice (shared, on a body)  the module that ends it early  crawler HUD (the line under the bar)
//
// The interaction session (the channel) is separate from the object's persistent state: a portal that is open stays
// open while someone channels it. Only the authoritative machine completes or cancels; every machine counts the bar
// down, so it moves smoothly.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// What a channel will do when it completes. One entry per kind of interactable object.
enum class ChannelAction : std::uint8_t {
    // A city portal into a dungeon (`entry_portals`).
    EnterDungeon,
    // A dungeon entrance back to the city (`entry_portals`).
    LeaveEntrance,
    // An extraction portal (`extraction_portals`).
    Extract,
    // A loot pile outside the safe areas: a chest, a monster's drop, a corpse (`world_loot`).
    OpenLoot,
    // A hidden door: a map wall piece that rolls aside to free a passage (`hidden_doors`).
    OpenDoor
};

// The text of the bar while it fills (short: it must fit the HUD's text box).
[[nodiscard]] std::string_view channel_action_label(ChannelAction action);

// A timed interaction in progress (shared, on the body that channels). Counted down on every machine; only the
// authoritative machine completes or cancels it (removes it).
struct Channel {
    ChannelAction action = ChannelAction::EnterDungeon;
    // Ticks until it completes (counts down).
    std::uint32_t ticks_left = 0;
    // Ticks the whole channel takes (fixed), so the bar's fill is `1 - ticks_left / total_ticks`.
    std::uint32_t total_ticks = 0;
    // Where the body's feet were when it started (horizontal), for the movement check.
    float start_x = 0.0F;
    float start_z = 0.0F;

    // A new channel of `total_ticks` (at least 1) started with the feet at `feet`.
    [[nodiscard]] static Channel start(ChannelAction action, std::uint32_t total_ticks, Vec3 feet);
    // How full the bar is, 0 at the start and 1 when it completes.
    [[nodiscard]] float fraction() const;
    // The feet's start place on the ground plane.
    [[nodiscard]] Vec2 start_xz() const {
        return Vec2{start_x, start_z};
    }

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.channel"};
    static void net_fields(auto& self, auto&& field) {
        field("action", self.action);
        field("ticks_left", self.ticks_left);
        field("total_ticks", self.total_ticks);
        field("start_x", self.start_x);
        field("start_z", self.start_z);
    }
    [[nodiscard]] bool operator==(const Channel&) const = default;
};

// The last reason a channel ended early (shared, on a body). `serial` grows with each, so the same text twice shows
// twice; the HUD shows it for a few seconds after it changes.
struct ChannelNotice {
    std::string text{};
    std::uint32_t serial = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.channel_notice"};
    static void net_fields(auto& self, auto&& field) {
        field("text", self.text);
        field("serial", self.serial);
    }
    [[nodiscard]] bool operator==(const ChannelNotice&) const = default;
};

// `text` as the notice after `notice` (nullptr: none yet), with the next serial.
[[nodiscard]] ChannelNotice next_channel_notice(const ChannelNotice* notice, std::string_view text);

// Why a channel ended early.
enum class ChannelInterruption : std::uint8_t {
    // The feet left the start place by more than the tolerance (or the body was moved).
    Moved,
    // A hit took hit points from the body (a blocked hit does not).
    Hurt,
    // The body started an attack or an ability.
    Attacked,
    // The body died.
    Died
};

// The line the player reads (short: it must fit the HUD's text box).
[[nodiscard]] std::string_view channel_interruption_notice(ChannelInterruption reason);

// Whether a channel that started at `start_xz` is interrupted, and why (the first that applies, in this order: death,
// a hit, an attack, movement). `tolerance` is the horizontal metres the feet may drift (noise of physics settling).
[[nodiscard]] std::optional<ChannelInterruption> channel_interruption(Vec2 start_xz, Vec3 feet, float tolerance,
                                                                      bool alive, bool hurt, bool attacked);

}  // namespace retreat::gameplay_api
