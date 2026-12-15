// Between this module's files.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_module_character_movement/state.hpp"

namespace retreat::modules_character_movement {

// A resource: `(jumps, dashes)` per player as last seen by the sounds.
struct MovementSoundsSeen {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> players;
};

// The `movement.input` line of an input. A float printed this way parses back to the same bits.
[[nodiscard]] std::string input_line(const PlayerInput& input, gameplay_api::LookAngles view);

// `value` wrapped into [0, turn).
[[nodiscard]] float wrapped(float value, float turn);

// Systems (module.cpp orders them).
void attach_state(engine_api::World& world);
void send_input(engine_api::World& world);
void move_characters(engine_api::World& world);
void teleport_respawned(engine_api::World& world);
void play_movement_sounds(engine_api::World& world);

// Command handlers.
engine_api::CommandResult input_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult capture_cursor_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult look_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_grounded_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_sprinting_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_speed_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_near_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_look_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_character_movement
