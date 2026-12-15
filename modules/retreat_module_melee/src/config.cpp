#include "retreat_module_melee/config.hpp"

#include <array>
#include <cmath>
#include <format>
#include <string_view>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_melee {

std::expected<void, std::string> MeleeConfig::validate() const {
    const std::array<std::pair<std::string_view, float>, 8> numbers{
        {{"one_handed_arc_degrees", one_handed_arc_degrees},
         {"two_handed_arc_degrees", two_handed_arc_degrees},
         {"swing_radius", swing_radius},
         {"guard_arc_degrees", guard_arc_degrees},
         {"guard_stamina_per_second", guard_stamina_per_second},
         {"stamina_rest_seconds", stamina_rest_seconds},
         {"fists.attack_seconds", fists.attack_seconds},
         {"fists.reach", fists.reach}}};
    for (const auto& [field, value] : numbers) {
        if (!(std::isfinite(value) && value >= 0.0F)) {
            return std::unexpected(
                std::format("{} must be 0 or more, got {}", field, engine_api::display_number(value)));
        }
    }
    if (const auto valid = combo.validate(); !valid) {
        return valid;
    }
    if (!gameplay_api::is_melee(fists.style)) {
        return std::unexpected("fists must be a melee style");
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&swing_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        return std::unexpected("swing_sound: " + valid.error().message);
    }
    return {};
}

std::uint32_t MeleeConfig::combo_steps(std::optional<gameplay_api::WeaponStyle> shown_style) const {
    if (!shown_style.has_value()) {
        return combo.bare_hands_steps;
    }
    if (*shown_style == gameplay_api::WeaponStyle::TwoHanded) {
        return combo.two_handed_steps;
    }
    return combo.one_handed_steps;
}

float MeleeConfig::arc_of(gameplay_api::WeaponStyle style) const {
    return style == gameplay_api::WeaponStyle::TwoHanded ? two_handed_arc_degrees : one_handed_arc_degrees;
}

}  // namespace retreat::modules_melee
