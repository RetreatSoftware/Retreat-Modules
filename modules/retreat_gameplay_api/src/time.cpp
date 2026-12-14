#include "retreat_gameplay_api/time.hpp"

#include <cmath>
#include <limits>

namespace retreat::gameplay_api {

namespace {
// Absorbs floating point noise, so that a whole number of ticks is not rounded one up.
constexpr double rounding_tolerance = 1.0e-4;
}  // namespace

std::uint32_t ticks_from_seconds(float seconds, engine_api::DurationNs timestep_ns) {
    const double timestep_seconds = static_cast<double>(timestep_ns) / 1.0e9;
    // std::ceil is exact on every target (not a libm transcendental).
    const double ticks = std::ceil(static_cast<double>(seconds) / timestep_seconds - rounding_tolerance);
    if (!(ticks > 0.0)) {
        return 0;
    }
    const std::uint32_t largest = std::numeric_limits<std::uint32_t>::max();
    return ticks >= static_cast<double>(largest) ? largest : static_cast<std::uint32_t>(ticks);
}

}  // namespace retreat::gameplay_api
