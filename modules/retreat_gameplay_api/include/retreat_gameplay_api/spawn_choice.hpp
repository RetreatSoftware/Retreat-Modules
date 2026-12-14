// Where a player appears: used for joining and for respawning (port of `spawn_choice.rs`).
#pragma once

#include <cstddef>
#include <optional>
#include <span>

#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::gameplay_api {

// The index of the point farthest from the nearest position in `occupied`; the first such point on a tie (so the
// first point when nobody is around). Empty when there are no points.
[[nodiscard]] std::optional<std::size_t> choose_spawn_point(std::span<const SpawnPoint> points,
                                                            std::span<const Vec3> occupied);

}  // namespace retreat::gameplay_api
