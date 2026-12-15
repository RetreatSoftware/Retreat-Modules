// Map pieces only where they are needed (scaling plan S1; engine contract MapZone / ActiveMapZones). The engine keeps
// pieces of inactive zones out of physics and drawing; this module says which pieces belong to which area and which
// areas are needed.
//
// - Tagging: every fixed PhysicsBody whose centre lies in an area's rectangle gets the engine's MapZone of that area,
//   once, when it appears. Pieces outside every area stay untagged (always present).
// - Where the game is decided (server, or a machine without a network): the home area (where logins, deaths and
//   returns arrive), the area of every character (a pending PhysicsTeleport counts as where it is, so an arrival's
//   floor is there in the tick of the teleport), and the area of every other moving body (monsters of a dungeon with
//   an open gate stand on their floor while nobody is there). Bodyless things (loot piles, portals, markers) need no
//   floor: a closed dungeon keeps its chests and portal spots without its pieces.
// - A network client: only the area of its own character; with no character yet (a login or character screen) the
//   home area. Bodies of other areas are not sent to it (interest), so nothing it simulates stands there.
//
// The rule is needed_areas (pure, tested); decide_map_zones gathers its inputs.
#include <string_view>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/map_zones.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_areas/module.hpp"

namespace retreat::modules_areas {

AreaIdSet needed_areas(ZoneRole role, std::optional<std::string_view> home,
                       std::optional<std::string_view> own_character, std::span<const std::string_view> characters,
                       std::span<const std::string_view> moving) {
    AreaIdSet needed;
    if (role == ZoneRole::Authority) {
        if (home) {
            needed.emplace(*home);
        }
        for (const auto area : characters) {
            needed.emplace(area);
        }
        for (const auto area : moving) {
            needed.emplace(area);
        }
    } else if (const auto own = own_character ? own_character : home) {
        needed.emplace(*own);
    }
    return needed;
}

// Tags every new fixed body inside an area with that area's zone (see the file comment).
void tag_map_pieces(engine_api::World& world) {
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        return;
    }
    std::vector<std::pair<engine_api::Entity, std::string>> tags;
    std::vector<engine_api::Entity> seen;
    world.for_each_named_in_name_order<engine_api::PhysicsBody, engine_api::Transform>(
        [&](engine_api::Entity entity, engine_api::PhysicsBody& body, engine_api::Transform& transform) {
            if (world.has<MapPieceChecked>(entity)) {
                return;
            }
            seen.push_back(entity);
            if (body.kind != engine_api::PhysicsBodyKind::Fixed || world.has<engine_api::MapZone>(entity)) {
                return;
            }
            if (const auto* area = areas.at(transform.translation); area != nullptr) {
                tags.emplace_back(entity, area->id.value);
            }
        });
    for (auto& [entity, zone] : tags) {
        world.add<engine_api::MapZone>(entity, engine_api::MapZone{.zone = std::move(zone)});
    }
    for (const auto entity : seen) {
        world.add<MapPieceChecked>(entity);
    }
}

// Sets ActiveMapZones from needed_areas (only when it changes).
void decide_map_zones(engine_api::World& world) {
    const auto& areas = world.resource<const gameplay_api::MapAreas>();
    if (areas.areas.empty()) {
        return;
    }
    const auto size = world.resource<const gameplay_api::CharacterSize>();
    // A machine that does not accept network input decides the game (is_authority).
    const ZoneRole role =
        world.resource<const engine_api::NetInputQueue>().accepting ? ZoneRole::Client : ZoneRole::Authority;
    const auto own_player = gameplay_api::local_player_id(world.resource<const engine_api::NetLocalClient>(),
                                                          world.resource<const gameplay_api::SoloPlayer>());
    std::optional<std::string_view> own_character;
    std::vector<std::string_view> characters_in;
    world.for_each_unordered<gameplay_api::PlayerId, engine_api::Transform>(
        [&](engine_api::Entity entity, gameplay_api::PlayerId& player, engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            const auto* teleport = world.try_get<const engine_api::PhysicsTeleport>(entity);
            const auto* in_area = world.try_get<const gameplay_api::InArea>(entity);
            const auto center = teleport != nullptr ? teleport->position : transform.translation;
            const auto* area = area_for(areas, size.feet(center), in_area != nullptr ? &in_area->area : nullptr);
            if (area == nullptr) {
                return;
            }
            if (own_player && player == *own_player) {
                own_character = area->id.value;
            }
            characters_in.emplace_back(area->id.value);
        });
    std::vector<std::string_view> moving;
    if (role == ZoneRole::Authority) {
        world.for_each_unordered<engine_api::Transform, engine_api::PhysicsBody>(
            [&](engine_api::Entity entity, engine_api::Transform& transform, engine_api::PhysicsBody& body) {
                if (body.kind == engine_api::PhysicsBodyKind::Fixed || world.has<gameplay_api::PlayerId>(entity) ||
                    world.has<engine_api::RetiredEntity>(entity)) {
                    return;
                }
                const auto* teleport = world.try_get<const engine_api::PhysicsTeleport>(entity);
                const auto place = teleport != nullptr ? teleport->position : transform.translation;
                if (const auto* area = areas.at(place); area != nullptr) {
                    moving.emplace_back(area->id.value);
                }
            });
    }
    std::optional<std::string_view> home;
    if (const auto* home_area = areas.home(); home_area != nullptr) {
        home = home_area->id.value;
    }
    auto needed = needed_areas(role, home, own_character, characters_in, moving);
    auto& active = world.resource<engine_api::ActiveMapZones>();
    if (!active.only.has_value() || *active.only != needed) {
        active.only = std::move(needed);
    }
}

}  // namespace retreat::modules_areas
