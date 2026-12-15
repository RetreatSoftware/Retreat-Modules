// The melee module's tuning numbers (port of the config in `lib.rs`).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_module_melee/combo.hpp"

namespace retreat::modules_melee {

// Placeholder numbers (insert before installing the module to change).
struct MeleeConfig {
    // What bare hands do.
    gameplay_api::WeaponProfile fists{.style = gameplay_api::WeaponStyle::OneHanded,
                                      .damage = 4,
                                      .attack_seconds = 0.6F,
                                      .reach = 1.3F,
                                      .cost = 5};
    float one_handed_arc_degrees = 100.0F;
    float two_handed_arc_degrees = 150.0F;
    // Radius of the balls a swing sweeps.
    float swing_radius = 0.25F;
    float guard_arc_degrees = 120.0F;
    std::uint32_t stamina_per_block = 10;
    float guard_stamina_per_second = 6.0F;
    // How long stamina rests after a swing or while guarding.
    float stamina_rest_seconds = 0.8F;
    // The combo: steps per style, chained wind-up, long recovery, finisher damage, window.
    MeleeCombo combo{};
    // A swing starts, heard from the swinger (empty: silent).
    std::optional<gameplay_api::SoundCue> swing_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
    // The combo's steps for what is shown in the main hand (empty: bare hands).
    [[nodiscard]] std::uint32_t combo_steps(std::optional<gameplay_api::WeaponStyle> shown_style) const;
    // The arc of a swing with `style`.
    [[nodiscard]] float arc_of(gameplay_api::WeaponStyle style) const;
    [[nodiscard]] bool operator==(const MeleeConfig&) const = default;
};

}  // namespace retreat::modules_melee
