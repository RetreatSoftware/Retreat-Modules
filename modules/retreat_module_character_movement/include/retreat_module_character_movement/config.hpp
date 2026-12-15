// The module's tuning numbers (metres, seconds, radians). Insert before install_character_movement to change them.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_character_movement {

struct MovementConfig {
    float walk_speed = 6.0F;
    float sprint_speed = 9.0F;
    // How fast the wanted speed is reached on the ground (per second).
    float ground_acceleration = 10.0F;
    // How fast a character slows on the ground (per second).
    float ground_friction = 6.0F;
    // Friction uses at least this speed, so slow slides stop.
    float stop_speed = 1.0F;
    float air_acceleration = 10.0F;
    // Most speed air control can add towards the wanted direction.
    float air_wish_speed = 1.0F;
    float gravity = 19.6F;
    float jump_height = 1.5F;
    float max_fall_speed = 25.0F;
    float dash_speed = 18.0F;
    float dash_seconds = 0.15F;
    float dash_cooldown_seconds = 3.0F;
    // Stamina a sprint drains per second while the character moves (characters with Vitals only; without stamina left
    // there is no sprint).
    float sprint_stamina_per_second = 12.0F;
    // Stamina one dash (the dodge) costs; without that much it does not start.
    std::uint32_t dash_stamina = 20;
    // How long stamina rests after a sprint or dash before it regenerates.
    float stamina_rest_seconds = 0.8F;
    // Radians of view per count of mouse movement.
    float mouse_sensitivity = 0.0022F;
    // Furthest a player can look up or down.
    float max_pitch = 85.0F * (coresdk_math::pi / 180.0F);
    // Highest step climbed and walked down without leaving the ground.
    float step_height = 0.35F;
    // Steepest ground a character walks on.
    float max_slope_degrees = 45.0F;
    // Heard from a character that jumps.
    std::optional<gameplay_api::SoundCue> jump_sound{};
    // Heard from a character that dashes.
    std::optional<gameplay_api::SoundCue> dash_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
};

}  // namespace retreat::modules_character_movement
