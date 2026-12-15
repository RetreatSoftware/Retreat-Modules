// What a shot looks and sounds like: a flash at the muzzle, a streak of glowing dots to where it went, and the shot
// from the shooter (port of tracer.rs). All are one-shot events with ids made from the shooter and its shot number, so
// a replayed or corrected tick never repeats a shot.
#pragma once

#include <vector>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_rifle {

// Where the dots of a tracer from `muzzle` to `end` are, nearest first: evenly spread, none at the muzzle itself, the
// last one at the end. Empty for a shot of no length.
[[nodiscard]] std::vector<gameplay_api::Vec3> tracer_points(gameplay_api::Vec3 muzzle, gameplay_api::Vec3 end);

}  // namespace retreat::modules_rifle
