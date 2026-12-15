// The module's tuning numbers (port of `config.rs`).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_health {

// A game changes these by inserting the resource before installing the module.
struct HealthConfig {
    std::uint32_t max_health = 100;
    // Time between death and respawn.
    float respawn_delay_seconds = 3.0F;
    // Time after a (re)spawn in which damage is ignored; 0 turns it off.
    float spawn_protection_seconds = 1.0F;
    // A living player below this height dies.
    float fall_out_height = -10.0F;
    // Heard from a player that dies.
    std::optional<gameplay_api::SoundCue> death_sound{};
    // Heard from a player that comes back.
    std::optional<gameplay_api::SoundCue> respawn_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const HealthConfig&) const = default;
};

}  // namespace retreat::modules_health
