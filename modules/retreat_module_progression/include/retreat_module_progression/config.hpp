// Placeholder numbers and switches (port of `ProgressionConfig`).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_progression/xp.hpp"

namespace retreat::modules_progression {

// A game changes these by inserting the resource before installing the module.
struct ProgressionConfig {
    XpCurve curve{.first = 40, .per_level = 20};
    std::uint32_t max_level = 60;
    gameplay_api::StatRules stat_rules{.base = {5, 5, 5, 5},
                                       .per_level = {1, 1, 1, 1},
                                       .base_health = 60,
                                       .health_per_vitality = 8,
                                       .base_stamina = 60,
                                       .stamina_per_agility = 4,
                                       .base_mana = 20,
                                       .mana_per_intelligence = 6,
                                       .power_percent_per_point = 3};
    // The test experience from clients and its panel (off by default; a testbed turns it on).
    bool test_commands = false;
    // Whether the stats line (`STR 5  AGI 5 ...`, widget `hud_4_stats`) is drawn (a game that shows stats elsewhere,
    // such as the equipment window, turns it off).
    bool show_stats_line = true;
    // How much the test button gives.
    std::uint32_t test_xp = 250;
    // A level up, heard by its player (none: silent).
    std::optional<gameplay_api::SoundCue> level_up_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const ProgressionConfig&) const = default;
};

}  // namespace retreat::modules_progression
