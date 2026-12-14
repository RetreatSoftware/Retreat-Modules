#include "retreat_gameplay_api/shown_actions.hpp"

#include <cmath>
#include <limits>

namespace retreat::gameplay_api {

namespace {

// Rust's `(seconds.max(0.0) * 1000.0).round() as u32`: NaN and negative are 0, too large saturates.
std::uint32_t millis(float seconds) {
    const float value = (seconds > 0.0F ? seconds : 0.0F) * 1000.0F;
    if (value >= 4294967296.0F) {
        return std::numeric_limits<std::uint32_t>::max();
    }
    return static_cast<std::uint32_t>(std::round(value));
}

}  // namespace

void ShownActions::count_attack(std::optional<WeaponStyle> style, float seconds) {
    ++attacks;
    attack_style = style;
    attack_millis = millis(seconds);
    attack_step = 0;
    attack_windup_millis = 0;
    attack_recover_millis = 0;
}

void ShownActions::count_combo_attack(std::optional<WeaponStyle> style, std::uint32_t step, float windup_seconds,
                                      float recover_seconds) {
    count_attack(style, windup_seconds + recover_seconds);
    attack_step = step;
    attack_windup_millis = millis(windup_seconds);
    attack_recover_millis = millis(recover_seconds);
}

}  // namespace retreat::gameplay_api
