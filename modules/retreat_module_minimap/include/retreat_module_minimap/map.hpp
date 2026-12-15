// Where things lie on the map, pure (port of `map_point` and `wall_rects`).
#pragma once

#include <span>
#include <vector>

#include "retreat_engine_api/ui_color.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/area.hpp"

namespace retreat::modules_minimap {

// A fixed box of the world: its middle and half extents.
struct WallBox {
    gameplay_api::Vec3 center;
    gameplay_api::Vec3 half;
};

// Where `position` lies on the map of `area` (0 to 1, x to the right = east, y downwards = south): the area's larger
// side fills the square, the other is centered.
[[nodiscard]] engine_api::UiVec2 map_point(const gameplay_api::Area& area, gameplay_api::Vec3 position);

// The walls of `area` among `boxes`: footprints of the boxes that reach `min_height` and touch the area, on the map.
[[nodiscard]] std::vector<engine_api::HudMapRect> wall_rects(const gameplay_api::Area& area,
                                                             std::span<const WallBox> boxes, float min_height,
                                                             engine_api::SrgbColor color);

}  // namespace retreat::modules_minimap
