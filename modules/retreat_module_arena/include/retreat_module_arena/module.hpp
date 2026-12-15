// Arena module: maps as data, built from fixed physics boxes.
//
// - `arena.load <map>` spawns every piece of the map as a fixed PhysicsBody named `arena/<piece>` and fills the
//   contract resources (SpawnPoints, PickupSpots, ...). One map per session: a second load is an error (removed bodies
//   keep their names for the engine's rollback window, so switching maps is not built).
// - Every machine (server and clients) loads the map itself; fixed bodies are not replicated.
// - A map is refused when a spawn point would put a character inside geometry, outside the arena or in the air
//   (validate_map).
//
// Maps: the module's own `graybox` (the arena) and every map a game adds with add_arena_map. A map only one game uses
// is that game's data, not this module's.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_module_arena/map.hpp"

namespace retreat::modules_arena {

// The graybox arena: 60 x 60 m floor, 4 m walls, a 1 m and a 2 m platform, a staircase, cover and pillars.
[[nodiscard]] ArenaMap graybox_map();

using MapBuilder = ArenaMap (*)();

// Every loadable map: its id and the function that builds it, in the order they were added (a resource).
struct ArenaMaps {
    std::vector<std::pair<std::string, MapBuilder>> maps{{"graybox", &graybox_map}};

    // The builder of map `id`, or nullptr.
    [[nodiscard]] MapBuilder get(std::string_view id) const;
    // Every map id joined by ", ".
    [[nodiscard]] std::string ids() const;
};

// Makes `arena.load <id>` build the map from `build`; before or after install_arena. Throws std::invalid_argument when
// `id` is taken: two maps with one id would make the loaded map depend on the order of installs.
void add_arena_map(engine_api::App& app, std::string id, MapBuilder build);

// Marks an entity built from a map piece (a component).
struct ArenaPiece {
    PieceKind kind = PieceKind::Floor;
};

// The id of the loaded map; absent until `arena.load` succeeds (a resource).
struct LoadedArena {
    std::string id{};
};

// The entity name of a map piece: `arena/<piece>`.
[[nodiscard]] std::string piece_entity_name(std::string_view piece);

// Positions of the graybox layout's source (centimetres, Z up, +X forward, +Y right) to Retreat's (metres, Y up, -Z
// forward, +X right), and back.
[[nodiscard]] gameplay_api::Vec3 source_cm_to_retreat(gameplay_api::Vec3 source);
[[nodiscard]] gameplay_api::Vec3 retreat_to_source_cm(gameplay_api::Vec3 position);

void install_arena(engine_api::App& app);

}  // namespace retreat::modules_arena
