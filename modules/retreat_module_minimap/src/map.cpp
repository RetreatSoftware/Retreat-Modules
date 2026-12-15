#include "retreat_module_minimap/map.hpp"

#include <algorithm>
#include <limits>
#include <span>
#include <vector>

namespace retreat::modules_minimap {

engine_api::UiVec2 map_point(const gameplay_api::Area& area, gameplay_api::Vec3 position) {
    const float extent_x = area.max.x - area.min.x;
    const float extent_y = area.max.y - area.min.y;
    const float side = std::max(std::max(extent_x, extent_y), std::numeric_limits<float>::epsilon());
    const float origin_x = (area.min.x + area.max.x) / 2.0F - side / 2.0F;
    const float origin_y = (area.min.y + area.max.y) / 2.0F - side / 2.0F;
    return {(position.x - origin_x) / side, (position.z - origin_y) / side};
}

std::vector<engine_api::HudMapRect> wall_rects(const gameplay_api::Area& area, std::span<const WallBox> boxes,
                                               float min_height, engine_api::SrgbColor color) {
    std::vector<engine_api::HudMapRect> rects;
    for (const WallBox& box : boxes) {
        if (!(box.center.y + box.half.y >= min_height)) {
            continue;
        }
        const float low_x = box.center.x - box.half.x;
        const float low_z = box.center.z - box.half.z;
        const float high_x = box.center.x + box.half.x;
        const float high_z = box.center.z + box.half.z;
        if (!(low_x <= area.max.x && low_z <= area.max.y && high_x >= area.min.x && high_z >= area.min.y)) {
            continue;
        }
        rects.push_back(engine_api::HudMapRect{
            .min = map_point(area, {box.center.x - box.half.x, box.center.y - box.half.y, box.center.z - box.half.z}),
            .max = map_point(area, {box.center.x + box.half.x, box.center.y + box.half.y, box.center.z + box.half.z}),
            .color = color});
    }
    return rects;
}

}  // namespace retreat::modules_minimap
