#include "retreat_module_arena/map.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "retreat_engine_api/number_text.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_arena {

namespace {

using gameplay_api::SpawnPoint;
using gameplay_api::Vec3;

// Surfaces closer than this are touching, not overlapping (metres).
constexpr float touch_tolerance = 1.0e-3F;

bool is_finite(Vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

std::string text(Vec3 value) {
    return "[" + engine_api::display_number(value.x) + ", " + engine_api::display_number(value.y) + ", " +
           engine_api::display_number(value.z) + "]";
}

// How far two boxes reach into each other on one axis.
float overlap(float a_min, float a_max, float b_min, float b_max) {
    return (a_max < b_max ? a_max : b_max) - (a_min < b_min ? b_min : a_min);
}

bool overlaps(Vec3 min, Vec3 max, const MapPiece& piece) {
    return overlap(min.x, max.x, piece.min.x, piece.max.x) > touch_tolerance &&
           overlap(min.y, max.y, piece.min.y, piece.max.y) > touch_tolerance &&
           overlap(min.z, max.z, piece.min.z, piece.max.z) > touch_tolerance;
}

bool stands_on(Vec3 feet, const MapPiece& piece) {
    return std::abs(piece.max.y - feet.y) <= touch_tolerance && feet.x >= piece.min.x && feet.x <= piece.max.x &&
           feet.z >= piece.min.z && feet.z <= piece.max.z;
}

struct Place {
    const char* what = "";
    std::string name{};
    Vec3 feet{};
};

// Everything besides spawn points and pickup spots that a character must be able to stand at, in the order checked.
std::vector<Place> places(const ArenaMap& map) {
    std::vector<Place> found;
    found.reserve(map.monster_spots.size() + map.chest_spots.size());
    for (const auto& spot : map.monster_spots) {
        found.push_back({.what = "monster spot", .name = spot.name, .feet = spot.feet});
    }
    for (const auto& spot : map.chest_spots) {
        found.push_back({.what = "chest spot", .name = spot.name, .feet = spot.feet});
    }
    for (const auto& spot : map.extraction_spots) {
        found.push_back({.what = "extraction spot", .name = spot.name, .feet = spot.feet});
    }
    for (const auto& spot : map.entry_portals) {
        found.push_back({.what = "entry portal", .name = spot.name, .feet = spot.position});
    }
    for (const auto& spot : map.dungeon_entrances) {
        found.push_back({.what = "dungeon entrance", .name = spot.name, .feet = spot.feet});
    }
    return found;
}

void check_portals(const ArenaMap& map, const gameplay_api::MapAreas& areas, std::vector<std::string>& problems) {
    for (const auto& portal : map.entry_portals) {
        const gameplay_api::Area* from = areas.at(portal.position);
        if (from != nullptr && !from->rules.safe) {
            problems.push_back("entry portal `" + portal.name + "` must stand in a safe area (the city)");
        }
        const auto target = std::ranges::find_if(
            areas.areas, [&](const gameplay_api::Area& area) { return area.id.value == portal.dungeon.value; });
        if (target == areas.areas.end()) {
            problems.push_back("entry portal `" + portal.name + "` leads to area `" + portal.dungeon.value +
                               "`, which the map does not have");
            continue;
        }
        const auto entrances = std::ranges::count_if(
            map.dungeon_entrances, [&](const auto& entrance) { return target->contains(entrance.feet); });
        if (entrances != 1) {
            problems.push_back("entry portal `" + portal.name + "` leads to `" + portal.dungeon.value +
                               "`, which has " + std::to_string(entrances) +
                               " entrances; a dungeon needs exactly 1 (`dungeon_entrances`)");
        }
    }
}

}  // namespace

std::optional<std::string> spawn_point_problem(const ArenaMap& map, const SpawnPoint& spawn) {
    if (!is_finite(spawn.feet) || !std::isfinite(spawn.yaw)) {
        return "position and yaw must be finite numbers";
    }
    const Vec3 feet = spawn.feet;
    // Maps are made for the default (human) size; a smaller character fits wherever it does.
    const gameplay_api::CharacterSize size{};
    const Vec3 min = feet - Vec3(size.radius, 0.0F, size.radius);
    const Vec3 max = feet + Vec3(size.radius, size.height, size.radius);
    const float limit = map.half_extent + touch_tolerance;
    if (min.x < -limit || min.z < -limit || max.x > limit || max.z > limit) {
        return "is outside the arena";
    }
    for (const MapPiece& piece : map.pieces) {
        if (overlaps(min, max, piece)) {
            return "is inside `" + piece.name + "`";
        }
    }
    if (!std::ranges::any_of(map.pieces, [&](const MapPiece& piece) { return stands_on(feet, piece); })) {
        return "does not stand on any piece";
    }
    return std::nullopt;
}

std::vector<std::string> validate_map(const ArenaMap& map) {
    std::vector<std::string> problems;
    for (std::size_t index = 0; index < map.pieces.size(); ++index) {
        const MapPiece& piece = map.pieces[index];
        for (std::size_t other = 0; other < index; ++other) {
            if (map.pieces[other].name == piece.name) {
                problems.push_back("piece name `" + piece.name + "` is used twice");
                break;
            }
        }
        const Vec3 size = piece.size();
        if (!is_finite(piece.min) || !is_finite(piece.max) || !(size.x > 0.0F && size.y > 0.0F && size.z > 0.0F)) {
            problems.push_back("piece `" + piece.name + "` needs finite corners with min below max on every axis");
        }
    }
    if (map.spawn_points.size() < gameplay_api::max_players) {
        problems.push_back(std::to_string(map.spawn_points.size()) + " spawn points, at least " +
                           std::to_string(gameplay_api::max_players) + " are needed");
    }
    const float apart = 2.0F * gameplay_api::CharacterSize{}.radius;
    for (std::size_t index = 0; index < map.spawn_points.size(); ++index) {
        const SpawnPoint& spawn = map.spawn_points[index];
        if (const auto problem = spawn_point_problem(map, spawn)) {
            problems.push_back("spawn point " + std::to_string(index) + " at " + text(spawn.feet) + " " + *problem);
        }
        for (std::size_t other = 0; other < index; ++other) {
            const Vec3 delta = map.spawn_points[other].feet - spawn.feet;
            if ((delta.x * delta.x) + (delta.y * delta.y) + (delta.z * delta.z) < apart * apart) {
                problems.push_back("spawn point " + std::to_string(index) + " overlaps an earlier one");
                break;
            }
        }
    }
    gameplay_api::MapAreas areas;
    areas.areas = map.areas;
    for (std::string& problem : areas.problems()) {
        problems.push_back(std::move(problem));
    }
    if (!areas.areas.empty()) {
        for (std::size_t index = 0; index < map.spawn_points.size(); ++index) {
            const Vec3 feet = map.spawn_points[index].feet;
            if (areas.at(feet) == nullptr) {
                problems.push_back("spawn point " + std::to_string(index) + " at " + text(feet) + " is in no area");
            }
        }
        const gameplay_api::Area* home = areas.home();
        if (home != nullptr && gameplay_api::MapAreas::spawn_points_in(map.spawn_points, *home).empty()) {
            problems.push_back("the home area `" + home->id.value + "` has no spawn point for new characters");
        }
    }
    check_portals(map, areas, problems);
    std::vector<std::string> spot_names;
    for (const Place& place : places(map)) {
        const std::string what = place.what;
        if (std::ranges::find(spot_names, place.name) != spot_names.end()) {
            problems.push_back(what + " name `" + place.name + "` is used twice");
        }
        spot_names.push_back(place.name);
        if (const auto problem = spawn_point_problem(map, {.feet = place.feet, .yaw = 0.0F})) {
            problems.push_back(what + " `" + place.name + "` at " + text(place.feet) + " " + *problem);
        }
        if (!areas.areas.empty() && areas.at(place.feet) == nullptr) {
            problems.push_back(what + " `" + place.name + "` at " + text(place.feet) + " is in no area");
        }
    }
    for (std::size_t index = 0; index < map.pickup_spots.size(); ++index) {
        const auto& spot = map.pickup_spots[index];
        for (std::size_t other = 0; other < index; ++other) {
            if (map.pickup_spots[other].name == spot.name) {
                problems.push_back("pickup spot name `" + spot.name + "` is used twice");
                break;
            }
        }
        if (spot.name.empty() || spot.name.find_first_of(" \t\r\n") != std::string::npos || spot.kind.empty()) {
            problems.push_back("pickup spot `" + spot.name + "` needs a one word name and a kind");
        }
        // A player must be able to stand where it picks it up.
        if (const auto problem = spawn_point_problem(map, {.feet = spot.feet, .yaw = 0.0F})) {
            problems.push_back("pickup spot `" + spot.name + "` at " + text(spot.feet) + " " + *problem);
        }
    }
    return problems;
}

}  // namespace retreat::modules_arena
