#include "retreat_module_rifle/config.hpp"

#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_rifle {

std::expected<void, gameplay_api::GameplayError> RifleConfig::validate() const {
    if (magazine == 0) {
        return std::unexpected(gameplay_api::invalid_data("magazine must be at least 1"));
    }
    const std::array<std::pair<const char*, float>, 3> positive = {
        {{"fire_interval_seconds", fire_interval_seconds}, {"reload_seconds", reload_seconds}, {"range", range}}};
    for (const auto& [field, value] : positive) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            return std::unexpected(gameplay_api::invalid_data(
                std::format("{} must be more than 0, got {}", field, engine_api::display_number(value))));
        }
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 2> cues = {&shot_sound, &reload_sound};
    return gameplay_api::validate_cues(cues);
}

}  // namespace retreat::modules_rifle
