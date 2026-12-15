#include "retreat_module_vitals/regen.hpp"

#include <algorithm>
#include <cmath>

namespace retreat::modules_vitals {

std::uint32_t milli_per_tick(float per_second, engine_api::DurationNs tick_ns) {
    constexpr engine_api::DurationNs ns_per_second = 1'000'000'000;
    // Rust's `Duration::as_secs_f32`: whole seconds plus the nanosecond remainder, each rounded to f32 on its own.
    const engine_api::DurationNs whole_seconds = tick_ns / ns_per_second;
    const engine_api::DurationNs nanoseconds = tick_ns % ns_per_second;
    const float seconds =
        static_cast<float>(whole_seconds) + static_cast<float>(nanoseconds) / static_cast<float>(ns_per_second);
    const auto milli_float = static_cast<float>(gameplay_api::milli);
    return static_cast<std::uint32_t>(std::round(per_second * milli_float * seconds));
}

void regenerate(gameplay_api::Vitals& vitals, std::uint32_t stamina_milli, std::uint32_t mana_milli) {
    if (vitals.stamina_rest_ticks > 0) {
        --vitals.stamina_rest_ticks;
    } else {
        vitals.stamina_milli = std::min(vitals.stamina_milli + stamina_milli, vitals.stamina_max * gameplay_api::milli);
    }
    vitals.mana_milli = std::min(vitals.mana_milli + mana_milli, vitals.mana_max * gameplay_api::milli);
}

}  // namespace retreat::modules_vitals
