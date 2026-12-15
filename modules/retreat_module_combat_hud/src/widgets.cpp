// The HUD's widgets (port of widgets.rs). Lines that exist once per something are made from that count.
#include "retreat_module_combat_hud/widgets.hpp"

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_combat_hud {

// Registers every widget, hidden.
void register_widgets(engine_api::App& app, const CombatHudConfig& config) {
    using engine_api::HudAnchor;
    const auto numbered = [](std::string_view prefix, std::size_t count) {
        std::vector<std::string> ids;
        ids.reserve(count);
        for (std::size_t line = 0; line < count; ++line) {
            ids.push_back(std::format("{}{}", prefix, line));
        }
        return ids;
    };
    const auto& catalog = app.world().resource<gameplay_api::ItemCatalog>();
    std::size_t usable_items = 0;
    for (const auto& item : catalog.items) {
        usable_items += item.kind.kind == gameplay_api::ItemKind::Kind::Heal ? 1U : 0U;
    }
    const HudLines lines{.score_rows = numbered("hud_match_score_row", gameplay_api::max_players),
                         .kills = numbered("hud_kill", config.kill_feed_lines),
                         .items = numbered("hud_item", usable_items),
                         .pickups = numbered("hud_pickup", catalog.items.size())};
    const auto text = [&app](std::string_view id, HudAnchor anchor, float font_size) {
        engine_api::register_hud_widget(
            app,
            {.id = std::string(id), .anchor = anchor, .kind = engine_api::HudKind::text(font_size), .visible = false});
    };
    engine_api::register_hud_widget(app, {.id = std::string(crosshair_widget),
                                          .anchor = HudAnchor::Center,
                                          .kind = engine_api::HudKind::crosshair(config.crosshair_size),
                                          .visible = false});
    const float size = config.font_size;
    const float small = config.scoreboard_font_size;
    text(hit_widget, HudAnchor::Center, size);
    text(health_widget, HudAnchor::BottomLeft, size);
    text(respawn_widget, HudAnchor::Center, size);
    text(clock_widget, HudAnchor::TopCenter, size);
    text(result_widget, HudAnchor::TopCenter, size);
    for (const std::string& id : lines.pickups) {
        text(id, HudAnchor::BottomCenter, small);
    }
    // Above the health, which sorts first at the same corner.
    for (const std::string& id : lines.items) {
        text(id, HudAnchor::BottomLeft, size);
    }
    for (const gameplay_api::WeaponKind kind : gameplay_api::all_weapon_kinds) {
        text(ammo_widget(kind), HudAnchor::BottomRight, size);
    }
    text(score_head_widget, HudAnchor::TopCenter, small);
    for (const std::string& id : lines.score_rows) {
        text(id, HudAnchor::TopCenter, small);
    }
    for (const std::string& id : lines.kills) {
        text(id, HudAnchor::TopRight, small);
    }
    app.world().insert_resource(lines);
}

}  // namespace retreat::modules_combat_hud
