#include "retreat_gameplay_api/expedition.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"

namespace retreat::gameplay_api {

namespace {

// Distance on the ground plane.
float ground_distance(Vec3 a, Vec3 b) {
    const float x = a.x - b.x;
    const float z = a.z - b.z;
    return std::sqrt((x * x) + (z * z));
}

// Rust's f32::total_cmp as an integer key.
std::int32_t total_order_key(float value) {
    const auto bits = std::bit_cast<std::int32_t>(value);
    return bits ^ static_cast<std::int32_t>(static_cast<std::uint32_t>(bits >> 31) >> 1U);
}

// Feet of every live character except `except`.
std::vector<Vec3> other_feet(engine_api::World& world, std::optional<engine_api::Entity> except) {
    const CharacterSize size = world.resource<CharacterSize>();
    std::vector<Vec3> feet;
    world.for_each_named_in_name_order<const PlayerId, const engine_api::Transform>(
        [&](engine_api::Entity entity, const PlayerId&, const engine_api::Transform& transform) {
            if (except != entity && !world.has<engine_api::RetiredEntity>(entity)) {
                feet.push_back(size.feet(transform.translation));
            }
        });
    return feet;
}

}  // namespace

const EntryPortalSpot* EntryPortalSpots::near(Vec3 feet) const {
    const EntryPortalSpot* best = nullptr;
    std::int32_t best_key = 0;
    for (const EntryPortalSpot& spot : spots) {
        const float distance = ground_distance(spot.position, feet);
        if (!(distance <= spot.radius)) {
            continue;
        }
        const std::int32_t key = total_order_key(distance);
        if (best == nullptr || key < best_key || (key == best_key && spot.name < best->name)) {
            best = &spot;
            best_key = key;
        }
    }
    return best;
}

const DungeonEntrance* DungeonEntrances::of_area(const MapAreas& areas, const AreaId& area) const {
    const auto found = std::ranges::find_if(entrances, [&](const DungeonEntrance& entrance) {
        const Area* at = areas.at(entrance.feet);
        return at != nullptr && at->id == area;
    });
    return found == entrances.end() ? nullptr : &*found;
}

const DungeonEntrance* DungeonEntrances::near(Vec3 feet) const {
    const auto found = std::ranges::find_if(entrances, [feet](const DungeonEntrance& entrance) {
        return ground_distance(entrance.feet, feet) <= entrance.radius;
    });
    return found == entrances.end() ? nullptr : &*found;
}

Announcement Announcement::create(std::string text, std::uint32_t lifetime_ticks) {
    return Announcement{.text = std::move(text), .ticks_left = lifetime_ticks, .lifetime_ticks = lifetime_ticks};
}

std::optional<SpawnPoint> city_arrival(engine_api::World& world, std::optional<engine_api::Entity> except) {
    const Area* found = world.resource<MapAreas>().home();
    if (found == nullptr) {
        return std::nullopt;
    }
    const std::vector<SpawnPoint> points = MapAreas::spawn_points_in(world.resource<SpawnPoints>().points, *found);
    const std::vector<Vec3> occupied = other_feet(world, except);
    const auto index = choose_spawn_point(points, occupied);
    if (!index) {
        return std::nullopt;
    }
    return points[*index];
}

void send_character_to(engine_api::World& world, engine_api::Entity body, SpawnPoint place) {
    const CharacterSize size = world.resource<CharacterSize>();
    std::optional<AreaId> area;
    if (const Area* found = world.resource<MapAreas>().at(place.feet)) {
        area = found->id;
    }
    world.add<engine_api::PhysicsTeleport>(body, engine_api::PhysicsTeleport{.position = size.center(place.feet)});
    if (area) {
        world.add<InArea>(body, InArea{.area = std::move(*area)});
    }
    if (auto* look = world.try_get<LookAngles>(body)) {
        look->yaw = place.yaw;
    }
}

}  // namespace retreat::gameplay_api
