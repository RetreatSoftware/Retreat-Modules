#include "retreat_module_ranged/config.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string_view>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_ranged {

std::expected<void, std::string> RangedConfig::validate() const {
    const std::array<std::pair<std::string_view, float>, 4> numbers{{{"arrow_speed", arrow_speed},
                                                                     {"bolt_speed", bolt_speed},
                                                                     {"arrow_radius", arrow_radius},
                                                                     {"bolt_radius", bolt_radius}}};
    for (const auto& [field, value] : numbers) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            return std::unexpected(
                std::format("{} must be more than 0, got {}", field, engine_api::display_number(value)));
        }
    }
    const std::array<std::pair<std::string_view, const std::optional<gameplay_api::SoundCue>*>, 2> cues{
        {{"bow_sound", &bow_sound}, {"bolt_sound", &bolt_sound}}};
    for (const auto& [field, cue] : cues) {
        const std::array<const std::optional<gameplay_api::SoundCue>*, 1> one{cue};
        if (const auto valid = gameplay_api::validate_cues(one); !valid) {
            return std::unexpected(std::format("{}: {}", field, valid.error().message));
        }
    }
    return {};
}

}  // namespace retreat::modules_ranged
