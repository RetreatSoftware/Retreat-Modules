// The ranged module's tuning numbers (port of the config in `lib.rs`).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_ranged {

// Placeholder numbers (insert before installing the module to change).
struct RangedConfig {
    // Metres per second.
    float arrow_speed = 45.0F;
    float bolt_speed = 28.0F;
    float arrow_radius = 0.08F;
    float bolt_radius = 0.2F;
    // How long stamina rests after a shot.
    float stamina_rest_seconds = 0.8F;
    // Drawing a bow or casting a bolt slows the shooter (contract AttackSlow) this long, to this percent of its speed.
    float draw_slow_seconds = 0.5F;
    std::uint32_t draw_slow_percent = 40;
    // A bow shot, heard from the shooter (empty: silent).
    std::optional<gameplay_api::SoundCue> bow_sound{};
    // A staff bolt, heard from the shooter (empty: silent).
    std::optional<gameplay_api::SoundCue> bolt_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
    [[nodiscard]] bool operator==(const RangedConfig&) const = default;
};

}  // namespace retreat::modules_ranged
