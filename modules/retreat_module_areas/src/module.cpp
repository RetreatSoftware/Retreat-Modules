#include "retreat_module_areas/module.hpp"

#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/art_zones.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/map_zones.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/physics_contract.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_areas {

namespace {

namespace api = engine_api;

constexpr std::string_view keep_system = "areas.keep_characters_in_areas";

void add_core_systems(api::App& app) {
    // After spawning (Act) so a new character has its area in the tick it appears.
    app.add_system(api::Schedule::FixedUpdate, api::system_desc(std::string(keep_system), &keep_characters_in_areas,
                                                                {std::string(gameplay_api::gameplay_act_set)}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("areas.zone_everything", &zone_everything, {std::string(keep_system)}));
}

void add_travel(api::App& app, const AreasConfig& config) {
    api::register_command(app, "areas.travel_test", "areas.travel_test <area>", &travel_test_command);
    api::allow_client_command(app, "areas.travel_test");
    std::vector<api::UiButtonEntry> entries;
    entries.reserve(config.test_travel.size());
    for (const auto& [label, area] : config.test_travel) {
        entries.push_back({.id = area, .label = label, .command_line = "areas.travel_test " + area});
    }
    api::register_panel(app, {.id = std::string(travel_panel),
                              .title = "Travel (test)",
                              .anchor = api::PanelAnchor::TopLeft,
                              .direction = api::PanelDirection::Row,
                              .entries = std::move(entries),
                              .visible = false});
    app.add_system(api::Schedule::Update, api::system_desc("areas.show_travel_panel", &show_travel_panel));
}

void add_map_zones(api::App& app) {
    // Declares the engine set `map_zone.systems` the two systems below belong to.
    api::add_physics_contract(app);
    // The tick's teleports (arrivals, deaths, returns) are written by gameplay.respawned. The engine's set
    // `map_zone.systems` has no order against gameplay, so the systems name it themselves.
    const std::string respawned(gameplay_api::gameplay_respawned_set);
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("areas.tag_map_pieces", &tag_map_pieces, {respawned, std::string(keep_system)}, {},
                                    {std::string(api::map_zone_set)}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("areas.decide_map_zones", &decide_map_zones, {"areas.tag_map_pieces"}, {},
                                    {std::string(api::map_zone_set)}));
}

}  // namespace

const gameplay_api::Area* area_for(const gameplay_api::MapAreas& areas, gameplay_api::Vec3 feet,
                                   const gameplay_api::AreaId* had) {
    if (const auto* here = areas.at(feet); here != nullptr) {
        return here;
    }
    if (had != nullptr) {
        if (const auto* kept = areas.get(had->value); kept != nullptr) {
            return kept;
        }
    }
    return areas.home();
}

void keep_characters_in_areas(api::World& world) {
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        return;
    }
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    world.for_each_named_in_name_order<gameplay_api::PlayerId, api::Transform>(
        [&](api::Entity entity, gameplay_api::PlayerId&, api::Transform& transform) {
            // A teleport not applied yet (it is applied in the physics step) already decides the area.
            const auto* teleport = world.try_get<const api::PhysicsTeleport>(entity);
            const auto center = teleport != nullptr ? teleport->position : transform.translation;
            const auto* current = world.try_get<const gameplay_api::InArea>(entity);
            const gameplay_api::AreaId* had = current != nullptr ? &current->area : nullptr;
            const auto* area = area_for(areas, size.feet(center), had);
            if (area == nullptr) {
                return;
            }
            if (current == nullptr || current->area != area->id) {
                world.add<gameplay_api::InArea>(entity, gameplay_api::InArea{.area = area->id});
            }
        });
}

void install_areas(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    const AreasConfig config = world.init_resource<AreasConfig>();
    api::register_command(app, "areas.move", "areas.move <player> <area>", &move_command);
    api::register_command(app, "areas.list", "areas.list", &list_command);
    api::register_command(app, "assert.area", "assert.area <player id|me|body name> <area>", &assert_area_command);
    api::register_hud_widget(app, {.id = std::string(area_name_widget),
                                   .anchor = api::HudAnchor::TopLeft,
                                   .kind = api::HudKind::text(20.0F),
                                   .visible = false});
    world.insert_resource(api::NetInterestRadius{.radius = config.interest_radius});
    add_core_systems(app);
    if (!config.test_travel.empty()) {
        add_travel(app, config);
    }
    if (config.unload_unneeded_areas) {
        world.init_resource<api::ActiveMapZones>();
        add_map_zones(app);
    }
    if (config.stream_area_art) {
        world.init_resource<api::WantedArtZones>();
        world.init_resource<api::RequiredArtZones>();
        app.add_system(api::Schedule::Update, api::system_desc("areas.decide_art_zones", &decide_art_zones, {}, {},
                                                               {std::string(api::art_zone_set)}));
    }
    if (config.show_area_name) {
        app.add_system(api::Schedule::Update, api::system_desc("areas.show_area_name", &show_area_name));
    }
}

}  // namespace retreat::modules_areas
