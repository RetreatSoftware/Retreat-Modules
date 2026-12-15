#include "retreat_module_crawler_hud/module.hpp"

#include <algorithm>
#include <string>
#include <vector>

#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "show.hpp"

namespace retreat::modules_crawler_hud {

void install_crawler_hud(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    const CrawlerHudConfig config = app.world().init_resource<CrawlerHudConfig>();
    if (config.cover_text_readouts) {
        auto& covered = app.world().resource<gameplay_api::ReadoutsCovered>();
        for (const auto fact : {gameplay_api::ReadoutFact::Health, gameplay_api::ReadoutFact::Vitals,
                                gameplay_api::ReadoutFact::Progress, gameplay_api::ReadoutFact::Abilities}) {
            if (!covered.covers(fact)) {
                covered.facts.push_back(fact);
            }
        }
    }
    const std::string stack(vitals_stack);
    const auto bar = [&](float height) { return engine_api::HudKind::bar(config.bar_width, height, stack); };
    const std::vector<std::pair<std::string_view, engine_api::HudKind>> stacked{
        {level_widget, engine_api::HudKind::badge(config.level_badge_size, stack)},
        {xp_widget, bar(config.xp_height)},
        {mana_widget, bar(config.mana_height)},
        {stamina_widget, bar(config.stamina_height)},
        {health_widget, bar(config.bar_height)}};
    for (const auto& [id, kind] : stacked) {
        engine_api::register_hud_widget(app, {.id = std::string(id),
                                              .anchor = engine_api::HudAnchor::BottomCenter,
                                              .kind = kind,
                                              .visible = false});
    }
    // Beside the bars, not above them: above, it took the height the item windows need.
    engine_api::register_hud_widget(app, {.id = std::string(abilities_widget),
                                          .anchor = engine_api::HudAnchor::BottomLeft,
                                          .kind = engine_api::HudKind::text(18.0F),
                                          .visible = false});
    engine_api::register_hud_widget(app, {.id = std::string(channel_widget),
                                          .anchor = engine_api::HudAnchor::BottomCenter,
                                          .kind = engine_api::HudKind::bar(config.channel_width, config.bar_height),
                                          .visible = false});
    engine_api::register_hud_widget(app, {.id = std::string(channel_notice_widget),
                                          .anchor = engine_api::HudAnchor::BottomCenter,
                                          .kind = engine_api::HudKind::text(18.0F),
                                          .visible = false});
    app.world().init_resource<ChannelNoticeMemory>();
    engine_api::register_hud_widget(app, {.id = std::string(protection_widget),
                                          .anchor = engine_api::HudAnchor::Center,
                                          .kind = engine_api::HudKind::text(22.0F),
                                          .visible = false});
    engine_api::register_hud_widget(app, {.id = std::string(announcement_widget),
                                          .anchor = engine_api::HudAnchor::TopCenter,
                                          .kind = engine_api::HudKind::text(18.0F),
                                          .visible = false});
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("crawler_hud.show_hud", &show_hud, {}, {},
                                           {std::string(engine_api::read_grid_views_set)}));
}

}  // namespace retreat::modules_crawler_hud
