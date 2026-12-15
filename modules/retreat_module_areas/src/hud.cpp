// This machine's area name at the top left (render only).
#include <expected>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_areas/module.hpp"

namespace retreat::modules_areas {

namespace {

// A failure here is a widget the module did not register: fatal, not a silent fallback.
void require_ok(const std::expected<void, std::string>& result) {
    if (!result) {
        throw engine_api::FatalError("areas: HUD widget update failed: " + result.error());
    }
}

// What players read for an area: its name and whether it is safe.
[[nodiscard]] std::string area_label(const gameplay_api::MapAreas& areas, const gameplay_api::InArea& in_area) {
    const auto* area = areas.get(in_area.area.value);
    if (area == nullptr) {
        return in_area.area.value;
    }
    if (area->rules.safe) {
        return area->name + " (safe)";
    }
    if (area->rules.pvp) {
        return area->name + " (PvP)";
    }
    return area->name;
}

}  // namespace

void show_area_name(engine_api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<const engine_api::NetLocalClient>(),
                                                     world.resource<const gameplay_api::SoloPlayer>());
    std::string label;
    if (local) {
        const auto& areas = world.resource<const gameplay_api::MapAreas>();
        world.for_each_unordered<gameplay_api::PlayerId, gameplay_api::InArea>(
            [&](engine_api::Entity, gameplay_api::PlayerId& player, gameplay_api::InArea& in_area) {
                if (player == *local && label.empty()) {
                    label = area_label(areas, in_area);
                }
            });
    }
    const bool visible = !label.empty();
    auto& hud = world.resource<engine_api::UiHud>();
    const auto* state = hud.widget(area_name_widget);
    if (state != nullptr && state->text == label && state->visible == visible) {
        return;
    }
    // The widget is registered by install_areas; a failure here would be a missing widget.
    require_ok(hud.set_text(area_name_widget, std::move(label)));
    require_ok(hud.set_visible(area_name_widget, visible));
}

}  // namespace retreat::modules_areas
