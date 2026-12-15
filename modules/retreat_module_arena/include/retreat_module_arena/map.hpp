// What a map is, and the pure rules a map must satisfy.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::modules_arena {

// What a piece is for; decides its graybox color.
enum class PieceKind : std::uint8_t { Floor, Wall, Platform, Stair, Cover, Pillar };

// One axis-aligned box of a map, in metres, Y up.
struct MapPiece {
    std::string name{};  // unique in the map; lowercase, digits and `_`
    PieceKind kind = PieceKind::Floor;
    gameplay_api::Vec3 min{};
    gameplay_api::Vec3 max{};

    [[nodiscard]] gameplay_api::Vec3 center() const {
        return (min + max) * 0.5F;
    }
    [[nodiscard]] gameplay_api::Vec3 size() const {
        return max - min;
    }
    [[nodiscard]] bool operator==(const MapPiece&) const = default;
};

// A whole map.
struct ArenaMap {
    float half_extent = 0.0F;  // the playable floor spans -half_extent..=half_extent on x and z
    std::vector<MapPiece> pieces{};
    // At least max_players, so everyone can start somewhere different.
    std::vector<gameplay_api::SpawnPoint> spawn_points{};
    std::vector<gameplay_api::PickupSpot> pickup_spots{};
    // Where services are used (town chest, gold deposit), each with a reach.
    std::vector<gameplay_api::ServiceSpot> service_spots{};
    // Areas (city, dungeons) with their rules; empty for a map without areas. When there are areas, every spawn point
    // lies in one.
    std::vector<gameplay_api::Area> areas{};
    std::vector<gameplay_api::MonsterSpot> monster_spots{};
    std::vector<gameplay_api::ChestSpot> chest_spots{};
    // Static portals of a safe area into a dungeon area.
    std::vector<gameplay_api::EntryPortalSpot> entry_portals{};
    std::vector<gameplay_api::ExtractionSpot> extraction_spots{};
    // Each dungeon's one fixed entrance portal, where everyone entering it arrives.
    std::vector<gameplay_api::DungeonEntrance> dungeon_entrances{};
};

// Why a character cannot appear at `spawn`, or nullopt when it can: its bounding box (a little larger than its
// capsule) must be inside the arena, overlap no piece and rest on one.
[[nodiscard]] std::optional<std::string> spawn_point_problem(const ArenaMap& map,
                                                             const gameplay_api::SpawnPoint& spawn);

// Every problem of a map, each saying what to fix. Empty means the map can be loaded.
[[nodiscard]] std::vector<std::string> validate_map(const ArenaMap& map);

}  // namespace retreat::modules_arena
