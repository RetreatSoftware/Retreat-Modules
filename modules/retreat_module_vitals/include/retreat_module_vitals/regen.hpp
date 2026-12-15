// Regeneration rules, pure (port of `milli_per_tick` and `regenerate`).
#pragma once

#include <cstdint>

#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/combat.hpp"

namespace retreat::modules_vitals {

// Thousandths of a point regenerated per tick for `per_second` (rounded, the same everywhere). The tick length is
// turned into seconds as Rust's `Duration::as_secs_f32` does (whole seconds plus nanoseconds / 1e9, both as f32).
[[nodiscard]] std::uint32_t milli_per_tick(float per_second, engine_api::DurationNs tick_ns);

// One tick of regeneration: stamina after its rest, mana always, never above the top.
void regenerate(gameplay_api::Vitals& vitals, std::uint32_t stamina_milli, std::uint32_t mana_milli);

}  // namespace retreat::modules_vitals
