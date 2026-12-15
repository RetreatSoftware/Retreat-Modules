// Interest zones and viewers for the engine (see the module docs), and the test travel panel.
#include <optional>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_areas/module.hpp"

namespace retreat::modules_areas {

namespace {

namespace api = engine_api;

// What one entity should get.
struct ZoneChange {
    api::Entity entity;
    std::optional<std::string> zone;
    std::optional<std::uint32_t> viewer;
};

}  // namespace

// Every replicated thing gets the zone of its area; players' characters are their viewers.
void zone_everything(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const gameplay_api::MapAreas areas = world.resource<const gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        return;
    }
    std::vector<ZoneChange> changes;
    world.for_each_unordered<api::Transform>([&](api::Entity entity, api::Transform& transform) {
        if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
            return;
        }
        const auto* body = world.try_get<const api::PhysicsBody>(entity);
        const auto* in_area = world.try_get<const gameplay_api::InArea>(entity);
        const bool moving = body != nullptr && body->kind != api::PhysicsBodyKind::Fixed;
        if (!(moving || world.has<api::NetPose>(entity) || in_area != nullptr)) {
            return;
        }
        std::optional<std::string> wanted_zone;
        if (in_area != nullptr) {
            wanted_zone = in_area->area.value;
        } else if (const auto* at = areas.at(transform.translation); at != nullptr) {
            wanted_zone = at->id.value;
        }
        const auto* zone = world.try_get<const api::NetInterestZone>(entity);
        ZoneChange change{.entity = entity, .zone = std::nullopt, .viewer = std::nullopt};
        if (wanted_zone && (zone == nullptr || zone->zone != *wanted_zone)) {
            change.zone = std::move(wanted_zone);
        }
        if (const auto* player = world.try_get<const gameplay_api::PlayerId>(entity); player != nullptr) {
            const auto* viewer = world.try_get<const api::NetViewer>(entity);
            if (viewer == nullptr || viewer->client_id != player->value) {
                change.viewer = player->value;
            }
        }
        if (change.zone || change.viewer) {
            changes.push_back(std::move(change));
        }
    });
    for (auto& change : changes) {
        if (change.zone) {
            world.add<api::NetInterestZone>(change.entity, api::NetInterestZone{.zone = std::move(*change.zone)});
        }
        if (change.viewer) {
            world.add<api::NetViewer>(change.entity, api::NetViewer{.client_id = *change.viewer});
        }
    }
}

// The test travel panel shows while this machine plays.
void show_travel_panel(api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<const api::NetLocalClient>(),
                                                      world.resource<const gameplay_api::SoloPlayer>());
    const bool wanted = player && gameplay_api::playing_body(world, *player).has_value();
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(travel_panel) != wanted) {
        if (const auto shown = panels.set_visible(travel_panel, wanted); !shown) {
            throw api::FatalError("areas: the travel panel `" + std::string(travel_panel) + "` is not registered");
        }
    }
}

}  // namespace retreat::modules_areas
