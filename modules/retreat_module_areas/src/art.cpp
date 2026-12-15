// Art of an area only where it is needed (scaling plan S2; engine art zones, WantedArtZones / RequiredArtZones; on with
// AreasConfig::stream_area_art). An art zone's id is the area's id; the game registers each area's art with the engine.
//
// - Wanted (placed, loading in the background): the area of this machine's own character (the home area without one:
//   the login and character screens show the city) and the destination of every door within
//   AreasConfig::art_preload_radius of its feet: an open gate (EntryGate, its dungeon), a static entry portal
//   (EntryPortalSpots, its dungeon), a dungeon's entrance and an extraction spot (both lead home). So the destination
//   usually loads while the player walks to the door, and the art of the place left behind is freed once the player
//   walks away from the way back.
// - Required (the player waits under the engine's loading screen until it is drawn): the own character's area, only
//   when there is an own character. A login screen never waits.
//
// Every machine decides for itself: the art is looks, never shared state. A machine with no own character (a server)
// wants the home area only, and the engine places nothing where nothing is drawn. The rule is wanted_art_areas (pure,
// tested); decide_art_zones gathers its inputs.
#include <cmath>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/art_zones.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_areas/module.hpp"

namespace retreat::modules_areas {

ArtAreas wanted_art_areas(std::optional<std::string_view> home, const std::optional<OwnCharacter>& own,
                          std::span<const ArtDoor> doors, float radius) {
    ArtAreas art;
    if (!own) {
        if (home) {
            art.wanted.emplace(*home);
        }
        return art;
    }
    art.wanted.emplace(own->area);
    art.required.emplace(own->area);
    for (const auto& door : doors) {
        const float across = door.position.x - own->feet.x;
        const float along = door.position.z - own->feet.z;
        if (std::sqrt((across * across) + (along * along)) <= radius) {
            art.wanted.insert(door.leads_to);
        }
    }
    return art;
}

namespace {

// Every door of the map with the area it leads to.
std::vector<ArtDoor> doors_of(engine_api::World& world) {
    std::vector<ArtDoor> doors;
    world.for_each_unordered<engine_api::Transform, gameplay_api::EntryGate>(
        [&](engine_api::Entity, engine_api::Transform& transform, gameplay_api::EntryGate& gate) {
            doors.push_back({.position = transform.translation, .leads_to = gate.dungeon.value});
        });
    if (const auto* portals = world.try_resource<const gameplay_api::EntryPortalSpots>(); portals != nullptr) {
        for (const auto& spot : portals->spots) {
            doors.push_back({.position = spot.position, .leads_to = spot.dungeon.value});
        }
    }
    const auto* home = world.resource<const gameplay_api::MapAreas>().home();
    if (home == nullptr) {
        return doors;
    }
    if (const auto* entrances = world.try_resource<const gameplay_api::DungeonEntrances>(); entrances != nullptr) {
        for (const auto& entrance : entrances->entrances) {
            doors.push_back({.position = entrance.feet, .leads_to = home->id.value});
        }
    }
    if (const auto* extractions = world.try_resource<const gameplay_api::ExtractionSpots>(); extractions != nullptr) {
        for (const auto& spot : extractions->spots) {
            doors.push_back({.position = spot.feet, .leads_to = home->id.value});
        }
    }
    return doors;
}

}  // namespace

// Sets the engine's WantedArtZones and RequiredArtZones from wanted_art_areas (only when they change).
void decide_art_zones(engine_api::World& world) {
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        return;
    }
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    const auto radius = world.resource<const AreasConfig>().art_preload_radius;
    const auto own_player = gameplay_api::local_player_id(world.resource<const engine_api::NetLocalClient>(),
                                                          world.resource<const gameplay_api::SoloPlayer>());
    std::optional<OwnCharacter> own;
    if (own_player) {
        world.for_each_unordered<gameplay_api::PlayerId, engine_api::Transform>(
            [&](engine_api::Entity entity, gameplay_api::PlayerId& player, engine_api::Transform& transform) {
                if (own || player != *own_player) {
                    return;
                }
                const auto* in_area = world.try_get<const gameplay_api::InArea>(entity);
                const auto feet = size.feet(transform.translation);
                if (const auto* area = area_for(areas, feet, in_area != nullptr ? &in_area->area : nullptr)) {
                    own = OwnCharacter{.area = area->id.value, .feet = feet};
                }
            });
    }
    std::optional<std::string_view> home;
    if (const auto* home_area = areas.home(); home_area != nullptr) {
        home = home_area->id.value;
    }
    const auto doors = doors_of(world);
    auto art = wanted_art_areas(home, own, doors, radius);
    auto& wanted = world.resource<engine_api::WantedArtZones>();
    if (!wanted.only.has_value() || *wanted.only != art.wanted) {
        wanted.only = std::move(art.wanted);
    }
    auto& required = world.resource<engine_api::RequiredArtZones>();
    if (required.zones != art.required) {
        required.zones = std::move(art.required);
    }
}

}  // namespace retreat::modules_areas
