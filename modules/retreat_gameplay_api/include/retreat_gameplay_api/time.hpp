// Config times are seconds; the simulation counts fixed ticks (port of `time.rs`).
#pragma once

#include <cstdint>

#include "retreat_engine_api/time.hpp"

namespace retreat::gameplay_api {

// The ticks of length `timestep_ns` that cover `seconds`, rounded up. Zero for zero, negative or NaN input, the
// largest u32 when it does not fit.
[[nodiscard]] std::uint32_t ticks_from_seconds(float seconds, engine_api::DurationNs timestep_ns);

}  // namespace retreat::gameplay_api
