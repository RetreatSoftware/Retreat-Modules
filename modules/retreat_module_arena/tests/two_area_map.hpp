// A 40 x 40 m safe home city around the origin and a 40 x 40 m dungeon 100 m east, each with a solid box; a portal
// from the city into the dungeon, its one entrance, a monster, a chest and an extraction spot. The module's own area
// rules are tested on it, independent of any game's map.
#pragma once

#include <cstddef>
#include <string>

#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_arena/map.hpp"

namespace retreat::modules_arena {

inline MapPiece box(std::string name, PieceKind kind, gameplay_api::Vec3 min, gameplay_api::Vec3 max) {
    return {.name = std::move(name), .kind = kind, .min = min, .max = max};
}

inline gameplay_api::Area test_area(const std::string& id, bool safe, float min_x, float max_x, bool home) {
    gameplay_api::Area area;
    area.id.value = id;
    area.name = id;
    area.rules.safe = safe;
    area.rules.pvp = !safe;
    area.rules.tier = safe ? 0U : 1U;
    area.min.x = min_x;
    area.min.y = -20.0F;
    area.max.x = max_x;
    area.max.y = 20.0F;
    area.home = home;
    return area;
}

inline ArenaMap two_area_map() {
    using gameplay_api::Vec3;
    ArenaMap map;
    map.half_extent = 121.0F;
    map.pieces = {box("city_floor", PieceKind::Floor, Vec3(-20.0F, -2.0F, -20.0F), Vec3(20.0F, 0.0F, 20.0F)),
                  box("city_block", PieceKind::Wall, Vec3(5.0F, 0.0F, 5.0F), Vec3(8.0F, 3.0F, 8.0F)),
                  box("dungeon_floor", PieceKind::Floor, Vec3(80.0F, -2.0F, -20.0F), Vec3(120.0F, 0.0F, 20.0F)),
                  box("dungeon_pillar", PieceKind::Pillar, Vec3(100.0F, 0.0F, -2.0F), Vec3(102.0F, 3.0F, 2.0F))};
    for (std::size_t index = 0; index < gameplay_api::max_players; ++index) {
        map.spawn_points.push_back(
            {.feet = Vec3(-14.0F + (4.0F * static_cast<float>(index)), 0.0F, -10.0F), .yaw = 0.0F});
    }
    map.spawn_points.push_back({.feet = Vec3(85.0F, 0.0F, -10.0F), .yaw = 0.0F});
    map.areas = {test_area("city", true, -20.0F, 20.0F, true), test_area("dungeon", false, 80.0F, 120.0F, false)};
    map.monster_spots = {{.name = "rat", .kind = "rat", .feet = Vec3(110.0F, 0.0F, 0.0F), .yaw = 0.0F}};
    map.chest_spots = {{.name = "chest", .kind = "small", .feet = Vec3(115.0F, 0.0F, 10.0F), .yaw = 0.0F}};
    gameplay_api::EntryPortalSpot portal;
    portal.name = "portal";
    portal.position = Vec3(0.0F, 0.0F, 15.0F);
    portal.radius = 2.0F;
    portal.dungeon.value = "dungeon";
    map.entry_portals = {portal};
    map.extraction_spots = {{.name = "exit", .feet = Vec3(115.0F, 0.0F, -10.0F)}};
    map.dungeon_entrances = {{.name = "entrance", .feet = Vec3(82.0F, 0.0F, 0.0F), .yaw = 0.0F, .radius = 1.5F}};
    return map;
}

}  // namespace retreat::modules_arena
