// How portals look, and when the "Portal" panel and its notice show. Render only.
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_api/visuals.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::modules_entry_portals {

namespace {

namespace api = engine_api;

// A failed panel or HUD update is a widget the module did not register: fatal, not a silent fallback.
template <typename Result>
void require_ok(const Result& result) {
    if (!result) {
        throw api::FatalError("entry_portals: UI update failed: " + result.error());
    }
}

constexpr gameplay_api::Vec3 portal_color{0.55F, 0.3F, 1.0F};
constexpr gameplay_api::Vec3 entrance_color{0.3F, 0.6F, 1.0F};
constexpr api::SrgbColor notice_color{1.0F, 0.75F, 0.3F, 1.0F};
constexpr api::SrgbColor notice_panel{0.05F, 0.05F, 0.08F, 0.7F};

}  // namespace

// A tall glowing gate at every city portal, made again when the map changes.
void place_city_portals(api::World& world) {
    const auto& spots = world.resource<const gameplay_api::EntryPortalSpots>().spots;
    auto& drawn = world.resource<CityPortalSpotsDrawn>();
    if (drawn.drawn && drawn.spots == spots) {
        return;
    }
    for (const auto entity : world.holders_of<CityPortalLook>()) {
        world.despawn(entity);
    }
    for (const auto& spot : spots) {
        const auto entity = world.spawn_named("entry_portal_look_" + spot.name);
        if (!entity) {
            report_spawn_failure("entry_portal_look_" + spot.name, entity.error());
            continue;
        }
        world.add<CityPortalLook>(*entity);
        world.add<api::BoxVisual>(*entity,
                                  api::BoxVisual{.size = {1.6F, 2.6F, 0.3F}, .color = portal_color, .glow = 1.5F});
        world.add<api::Transform>(*entity,
                                  api::Transform{.translation = spot.position + gameplay_api::Vec3{0.0F, 1.3F, 0.0F}});
    }
    drawn.spots = spots;
    drawn.drawn = true;
}

// A dungeon's entrance portal: a glowing blue gate that turns slowly.
void dress_entrance_portals(api::World& world) {
    std::vector<api::Entity> fresh;
    world.for_each_unordered<const gameplay_api::MapMarker>(
        [&](api::Entity entity, const gameplay_api::MapMarker& marker) {
            if (marker.kind == gameplay_api::MarkerKind::EntrancePortal && !world.has<EntranceDressed>(entity)) {
                fresh.push_back(entity);
            }
        });
    for (const auto entity : fresh) {
        world.add<EntranceDressed>(entity);
        // Centered on the floor at the arrival point: twice as tall as what shows.
        world.add<api::BoxVisual>(entity,
                                  api::BoxVisual{.size = {1.2F, 4.4F, 0.2F}, .color = entrance_color, .glow = 1.2F});
        world.add<api::VisualMotion>(entity, api::VisualMotion{.turn = 0.8F, .bob_height = 0.0F, .bob_seconds = 1.0F});
    }
}

// The "Portal" panel shows while this machine's character stands in a city portal, the "Entrance" panel while it stands
// in a dungeon entrance with its way out open; the last refusal shows at the top center while it stands in either.
void show_panel(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                      world.resource<const gameplay_api::SoloPlayer>());
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    bool enter = false;
    bool leave = false;
    bool near = false;
    std::string text;
    if (player) {
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            if (const auto* transform = world.try_get<const api::Transform>(playing->entity)) {
                const auto feet = size.feet(transform->translation);
                const bool in_city_portal = entry_place_near(world, feet).has_value();
                const bool in_entrance = world.resource<const gameplay_api::DungeonEntrances>().near(feet) != nullptr;
                enter = in_city_portal;
                leave = in_entrance && world.has<WayOut>(playing->entity);
                near = in_city_portal || in_entrance;
                if (const auto* notice = world.try_get<const PortalNotice>(playing->entity)) {
                    text = notice->text;
                }
            }
        }
    }
    auto& panels = world.resource<api::UiPanels>();
    for (const auto& [panel, wanted] : {std::pair{portal_panel, enter}, std::pair{exit_panel, leave}}) {
        if (panels.is_visible(panel) != wanted) {
            // Both panels are registered by install_entry_portals.
            require_ok(panels.set_visible(panel, wanted));
        }
    }
    if (!near) {
        text.clear();
    }
    auto& hud = world.resource<api::UiHud>();
    const auto* state = hud.widget(notice_widget);
    if (state == nullptr || state->text != text) {
        require_ok(hud.set_text(notice_widget, std::move(text)));
    }
    const api::HudStyle style{.color = notice_color, .panel = notice_panel};
    if (state == nullptr || !(state->style == style)) {
        require_ok(hud.set_style(notice_widget, style));
    }
    if (state == nullptr || !state->visible) {
        require_ok(hud.set_visible(notice_widget, true));
    }
}

}  // namespace retreat::modules_entry_portals
