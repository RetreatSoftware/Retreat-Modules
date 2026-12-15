// Spawner module: `spawner.rain <count>` drops `count` boxes (named `rain_<n>`) from above the scene, at
// SimulationRng positions and sizes, stacked in height so none overlap at the start. Action `rain` (key R) drops one.
#pragma once

#include <cstdint>

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_spawner {

// Most boxes one `spawner.rain` may drop (keeps a typo like `spawner.rain 10000` harmless).
inline constexpr std::uint32_t max_rain_count = 64;

// Marks a box dropped by `spawner.rain`.
struct RainBox {};

void install_spawner(engine_api::App& app);

}  // namespace retreat::modules_spawner
