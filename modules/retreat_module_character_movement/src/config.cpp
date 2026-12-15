#include "retreat_module_character_movement/config.hpp"

#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_character_movement {

std::expected<void, std::string> MovementConfig::validate() const {
    const std::array<std::pair<const char*, float>, 19> numbers{{
        {"walk_speed", walk_speed},
        {"sprint_speed", sprint_speed},
        {"ground_acceleration", ground_acceleration},
        {"ground_friction", ground_friction},
        {"stop_speed", stop_speed},
        {"air_acceleration", air_acceleration},
        {"air_wish_speed", air_wish_speed},
        {"gravity", gravity},
        {"jump_height", jump_height},
        {"max_fall_speed", max_fall_speed},
        {"dash_speed", dash_speed},
        {"dash_seconds", dash_seconds},
        {"dash_cooldown_seconds", dash_cooldown_seconds},
        {"sprint_stamina_per_second", sprint_stamina_per_second},
        {"stamina_rest_seconds", stamina_rest_seconds},
        {"mouse_sensitivity", mouse_sensitivity},
        {"max_pitch", max_pitch},
        {"step_height", step_height},
        {"max_slope_degrees", max_slope_degrees},
    }};
    for (const auto& [field, value] : numbers) {
        if (!(std::isfinite(value) && value >= 0.0F)) {
            return std::unexpected(
                std::format("{} must be 0 or more, got {}", field, engine_api::display_number(value)));
        }
    }
    if (max_slope_degrees >= 90.0F) {
        return std::unexpected("max_slope_degrees must be below 90");
    }
    if (max_pitch >= coresdk_math::half_pi) {
        return std::unexpected("max_pitch must be below a quarter turn");
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 2> cues{&jump_sound, &dash_sound};
    if (const auto checked = gameplay_api::validate_cues(cues); !checked) {
        return std::unexpected(checked.error().message);
    }
    return {};
}

}  // namespace retreat::modules_character_movement
