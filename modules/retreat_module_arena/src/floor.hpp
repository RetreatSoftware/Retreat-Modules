// The floor's tiled surface: a checkerboard, so distance and speed can be judged.
#pragma once

#include <memory>

#include "retreat_engine_assets/assets.hpp"

namespace retreat::modules_arena {

// One pixel per tile, drawn without blending between pixels.
[[nodiscard]] engine_assets::TextureRef floor_tiles();

}  // namespace retreat::modules_arena
