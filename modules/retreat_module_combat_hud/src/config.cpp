#include "retreat_module_combat_hud/config.hpp"

#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_combat_hud {

std::expected<void, gameplay_api::GameplayError> CombatHudConfig::validate() const {
    const std::array<std::pair<const char*, float>, 6> positive = {{{"hit_marker_seconds", hit_marker_seconds},
                                                                    {"font_size", font_size},
                                                                    {"crosshair_size", crosshair_size},
                                                                    {"scoreboard_font_size", scoreboard_font_size},
                                                                    {"kill_feed_seconds", kill_feed_seconds},
                                                                    {"pickup_seconds", pickup_seconds}}};
    for (const auto& [field, value] : positive) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            return std::unexpected(gameplay_api::invalid_data(
                std::format("{} must be more than 0, got {}", field, engine_api::display_number(value))));
        }
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues = {&hit_sound};
    return gameplay_api::validate_cues(cues);
}

}  // namespace retreat::modules_combat_hud
