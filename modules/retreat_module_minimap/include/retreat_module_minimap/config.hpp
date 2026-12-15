// Looks of the minimap (port of `MinimapConfig`). Insert before installing the module to change.
#pragma once

#include <utility>

#include "retreat_engine_api/ui_color.hpp"

namespace retreat::modules_minimap {

struct MinimapConfig {
    using Color = engine_api::SrgbColor;
    // Width and height in pixels.
    float size = 200.0F;
    // A fixed box is a wall when its top is at least this high (metres above 0).
    float wall_min_height = 0.5F;
    Color background{0.05F, 0.06F, 0.08F, 0.75F};
    Color wall_color{0.55F, 0.55F, 0.6F};
    // (size in pixels, color) of each mark.
    std::pair<float, Color> self_mark{9.0F, Color::white()};
    std::pair<float, Color> entrance_mark{8.0F, Color{0.3F, 0.6F, 1.0F}};
    std::pair<float, Color> extraction_mark{9.0F, Color{0.25F, 1.0F, 0.45F}};
    std::pair<float, Color> kill_reveal_mark{5.0F, Color{1.0F, 0.3F, 0.25F, 0.55F}};
    // A party member (crawler phase 5).
    std::pair<float, Color> party_mark{8.0F, Color{1.0F, 0.85F, 0.2F}};

    [[nodiscard]] bool operator==(const MinimapConfig&) const = default;
};

}  // namespace retreat::modules_minimap
