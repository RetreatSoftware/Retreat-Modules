#include "retreat_module_projectile_launcher/config.hpp"

#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_projectile_launcher {

std::expected<void, gameplay_api::GameplayError> LauncherConfig::validate() const {
    const auto fail = [](std::string message) {
        return std::unexpected(gameplay_api::invalid_data(std::move(message)));
    };
    if (magazine == 0) {
        return fail("magazine must be at least 1");
    }
    if (edge_damage > damage) {
        return fail("edge_damage must not be more than damage");
    }
    if (self_damage_percent > 100) {
        return fail("self_damage_percent must be 0 to 100");
    }
    const std::array<std::pair<const char*, float>, 7> positive = {{{"blast_radius", blast_radius},
                                                                    {"speed", speed},
                                                                    {"rocket_radius", rocket_radius},
                                                                    {"lifetime_seconds", lifetime_seconds},
                                                                    {"fire_interval_seconds", fire_interval_seconds},
                                                                    {"reload_seconds", reload_seconds},
                                                                    {"aim_range", aim_range}}};
    for (const auto& [field, value] : positive) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            return fail(std::format("{} must be more than 0, got {}", field, engine_api::display_number(value)));
        }
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 3> cues = {&launch_sound, &explosion_sound,
                                                                              &reload_sound};
    return gameplay_api::validate_cues(cues);
}

}  // namespace retreat::modules_projectile_launcher
