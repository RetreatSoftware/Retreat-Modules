// Between this module's files.
#pragma once

#include <optional>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_first_person_camera {

// On a camera that sits at a player's eyes.
struct EyeCamera {
    // Empty follows this machine's player.
    std::optional<gameplay_api::PlayerId> player{};
};

// Systems: ask the engine where each player is drawn, then place every following camera.
void track_drawn_poses(engine_api::World& world);
void place_cameras(engine_api::World& world);

// Command handlers.
engine_api::CommandResult follow_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult stop_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_eyes_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_first_person_camera
