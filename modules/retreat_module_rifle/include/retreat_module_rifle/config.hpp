// The module's tuning numbers (port of config.rs). A game changes them by inserting the resource before installing.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_rifle {

struct RifleConfig {
    // Hit points one hit removes.
    std::uint32_t damage = 20;
    // Time between two shots of automatic fire.
    float fire_interval_seconds = 0.15F;
    // Rounds in a full magazine; the reserve is unlimited.
    std::uint32_t magazine = 30;
    // Time a reload takes. It starts by itself when the magazine is empty.
    float reload_seconds = 1.5F;
    // How far a shot reaches, metres.
    float range = 100.0F;
    // Heard from the shooter at every shot.
    std::optional<gameplay_api::SoundCue> shot_sound;
    // Heard by the reloading player.
    std::optional<gameplay_api::SoundCue> reload_sound;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

}  // namespace retreat::modules_rifle
