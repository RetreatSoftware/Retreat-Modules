// The dungeons' fixed entrance portals (decided with the user 2026-11-28, changing the bible's random arrival point):
// where everyone arrives, the arrival announcements and the short way out.
#include <algorithm>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_entry_portals/module.hpp"

namespace retreat::modules_entry_portals {

namespace api = engine_api;

// Where the game is decided: every dungeon entrance of the loaded map is a permanent entity with the contract's
// MapMarker, sent to the whole dungeon (NetZoneWide), so every minimap there shows it.
void keep_entrances(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const auto entrances = world.resource<const gameplay_api::DungeonEntrances>().entrances;
    if (entrances.empty()) {
        return;
    }
    std::vector<std::string> present;
    world.for_each_unordered<const EntranceOf>([&](api::Entity entity, const EntranceOf& of) {
        if (!world.has<api::RetiredEntity>(entity)) {
            present.push_back(of.name);
        }
    });
    for (const auto& entrance : entrances) {
        if (std::ranges::find(present, entrance.name) != present.end()) {
            continue;
        }
        const auto entity = world.spawn_named(entrance_entity_name(entrance));
        if (!entity) {
            report_spawn_failure(entrance_entity_name(entrance), entity.error());
            continue;
        }
        world.add<EntranceOf>(*entity, EntranceOf{.name = entrance.name});
        world.add<api::NetPose>(*entity, api::NetPose{.translation = entrance.feet});
        world.add<api::Transform>(*entity, api::Transform{.translation = entrance.feet});
        world.add<api::NetZoneWide>(*entity);
        world.add<gameplay_api::MapMarker>(*entity,
                                           gameplay_api::MapMarker{.kind = gameplay_api::MarkerKind::EntrancePortal});
    }
}

// An arrival at `entrance`: announced to everyone in the dungeon for the configured time.
void announce_arrival(api::World& world, const gameplay_api::DungeonEntrance& entrance) {
    const float seconds = world.resource<const EntryPortalsConfig>().announcement_seconds;
    const auto lifetime =
        gameplay_api::ticks_from_seconds(seconds, world.resource<const api::FixedTime>().timestep_ns());
    if (lifetime == 0) {
        return;
    }
    const auto number = ++world.resource<ArrivalCount>().count;
    const auto entity = world.spawn_named("arrival_" + std::to_string(number));
    if (!entity) {
        report_spawn_failure("arrival_" + std::to_string(number), entity.error());
        return;
    }
    world.add<api::NetPose>(*entity, api::NetPose{.translation = entrance.feet});
    world.add<api::Transform>(*entity, api::Transform{.translation = entrance.feet});
    world.add<api::NetZoneWide>(*entity);
    world.add<gameplay_api::Announcement>(*entity,
                                          gameplay_api::Announcement::create(std::string(arrival_text), lifetime));
    world.add<ArrivalAnnouncement>(*entity, ArrivalAnnouncement{.ticks_left = lifetime});
}

// Where the game is decided: arrival announcements count down and go.
void age_announcements(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    world.for_each_named_in_name_order<ArrivalAnnouncement, gameplay_api::Announcement>(
        [&](api::Entity entity, ArrivalAnnouncement& arrival, gameplay_api::Announcement& announcement) {
            if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
                return;
            }
            if (arrival.ticks_left <= 1) {
                world.add<api::RemoveNetEntity>(entity);
                return;
            }
            --arrival.ticks_left;
            announcement.ticks_left = arrival.ticks_left;
        });
}

std::optional<gameplay_api::DungeonEntrance> entrance_at(api::World& world, api::Entity body) {
    const auto* transform = world.try_get<const api::Transform>(body);
    if (transform == nullptr) {
        return std::nullopt;
    }
    const auto feet = world.resource<const gameplay_api::CharacterSize>().feet(transform->translation);
    const auto* near = world.resource<const gameplay_api::DungeonEntrances>().near(feet);
    if (near == nullptr) {
        return std::nullopt;
    }
    return *near;
}

}  // namespace retreat::modules_entry_portals
