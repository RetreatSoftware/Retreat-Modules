// The module's systems, command handlers and local state, shared by its source files.
#pragma once

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_module_hidden_doors/module.hpp"

namespace retreat::modules_hidden_doors {

// The hits and attacks of this tick, read once for every channel (a resource).
struct ChannelEvents {
    // Bodies that lost hit points this tick.
    std::vector<engine_api::Entity> hurt{};
    // Bodies that started an attack or an ability this tick.
    std::vector<engine_api::Entity> attackers{};
};

// Pieces already reported as unusable (not a cuboid body), so the report is made once (a resource).
struct ReportedPieces {  // NOLINT(bugprone-exception-escape): MSVC's std containers allocate when moved
    std::set<std::string> pieces{};
};

// What this machine drew per door (a resource): the look entity per piece, and the pieces this module hid (only those
// are shown again).
struct DrawnDoors {  // NOLINT(bugprone-exception-escape): MSVC's std containers allocate when moved
    std::map<std::string, engine_api::Entity> looks{};
    std::map<std::string, engine_api::Entity> hidden{};
};

// The highest `opened` count of each door this machine has heard (the first sight is silent; a resource).
struct HeardDoors {  // NOLINT(bugprone-exception-escape): MSVC's std containers allocate when moved
    std::map<std::string, std::uint32_t> opened{};
};

// ---- door.cpp ----
// The piece entity of door `piece` (a live body named `arena/<piece>`), if it exists on this machine.
[[nodiscard]] std::optional<engine_api::Entity> piece_entity(engine_api::World& world, const std::string& piece);
// The piece's transform and half extents, if it is a cuboid body.
[[nodiscard]] std::optional<std::pair<engine_api::Transform, Vec3>> piece_box(engine_api::World& world,
                                                                              engine_api::Entity entity);
// Every live door entity on this machine: entity and state, by piece name.
[[nodiscard]] std::map<std::string, std::pair<engine_api::Entity, HiddenDoorState>> doors_here(
    engine_api::World& world);
// Ticks the roll of `door` takes (at least 1).
[[nodiscard]] std::uint32_t roll_ticks_total(engine_api::World& world, const HiddenDoor& door);
// How far the roll of `state` has gone (0 to 1), by its door's config.
[[nodiscard]] float roll_fraction(engine_api::World& world, const HiddenDoorState& state);
// Opens / closes the door entity `door` (where the game is decided).
void open_door(engine_api::World& world, engine_api::Entity door);
void close_door(engine_api::World& world, engine_api::Entity door);
void spawn_doors(engine_api::World& world);
void close_reset_doors(engine_api::World& world);
void advance_rolls(engine_api::World& world);
void sync_piece_tangibility(engine_api::World& world);

// ---- channel.cpp ----
void read_events(engine_api::World& world);
void run_channels(engine_api::World& world);
engine_api::CommandResult use_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- commands.cpp ----
engine_api::CommandResult open_now_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult close_now_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_door_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_rolled_command(engine_api::World& world, const engine_api::CommandArgs& args);

// ---- sounds.cpp ----
void play_open_sounds(engine_api::World& world);

// ---- looks.cpp (render only) ----
void dress_doors(engine_api::World& world);

}  // namespace retreat::modules_hidden_doors
