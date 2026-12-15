// Sizes and colors of the crawler HUD (port of `CrawlerHudConfig`). Insert before installing the module to change.
#pragma once

#include "retreat_engine_api/ui_color.hpp"

namespace retreat::modules_crawler_hud {

struct CrawlerHudConfig {
    using Color = engine_api::SrgbColor;
    // Width of the vitals bars (all four are as wide).
    float bar_width = 260.0F;
    // Height of the health bar (it carries the numbers) and of the channel bar.
    float bar_height = 18.0F;
    float stamina_height = 7.0F;
    float mana_height = 7.0F;
    float xp_height = 4.0F;
    // The level badge's width and height.
    float level_badge_size = 46.0F;
    Color level_color{0.95F, 0.85F, 0.5F};
    Color health_color{0.78F, 0.16F, 0.16F};
    Color stamina_color{0.85F, 0.7F, 0.15F};
    Color mana_color{0.2F, 0.38F, 0.9F};
    Color xp_color{0.55F, 0.3F, 0.8F};
    Color channel_color{0.95F, 0.85F, 0.35F};
    float channel_width = 260.0F;
    Color bar_background{0.05F, 0.05F, 0.08F, 0.75F};
    // The facts this HUD draws are left out of the modules' plain text readouts (contract ReadoutsCovered: health,
    // stamina and mana, level and experience, abilities).
    bool cover_text_readouts = true;

    [[nodiscard]] bool operator==(const CrawlerHudConfig&) const = default;
};

}  // namespace retreat::modules_crawler_hud
