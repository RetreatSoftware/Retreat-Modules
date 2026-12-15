// The movement rule: one tick of velocity, without a world or physics.
#pragma once

#include <cstdint>

#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_character_movement/config.hpp"
#include "retreat_module_character_movement/state.hpp"

namespace retreat::modules_character_movement {

// What one tick of movement starts from.
struct MovementStep {
    // The body's velocity as physics left it.
    gameplay_api::Vec3 velocity{};
    // Standing on walkable ground, as the engine's stepping reported it.
    bool grounded = false;
    float yaw = 0.0F;
    // False for the dead: they fall and slide to a stop but do not steer.
    bool can_act = true;
    // Sprinting is possible (stamina left, or no stamina pool at all).
    bool can_sprint = true;
    // A dash may start (stamina for it, or no stamina pool at all).
    bool can_dash = true;
    // Walking speed in percent of normal (100; less while the character's own attack slows it, which also stops
    // sprinting).
    std::uint32_t speed_percent = 100;
    engine_api::DurationNs tick = engine_api::default_fixed_timestep_ns;
};

// Advances `state` by one tick and returns the velocity the body should get.
[[nodiscard]] gameplay_api::Vec3 step_movement(MovementState& state, const MovementStep& step,
                                               const MovementConfig& config);

// A dash direction on the ground (x, z) relative to a look `yaw`: x to the right, y forward.
[[nodiscard]] gameplay_api::Vec2 dodge_relative_to_look(gameplay_api::Vec2 direction, float yaw);

}  // namespace retreat::modules_character_movement
