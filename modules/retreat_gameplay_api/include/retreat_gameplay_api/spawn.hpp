// Where players, loot, monsters and chests appear (port of `spawn.rs`). Map data: resources the map module fills.
#pragma once

#include <string>
#include <vector>

#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// A place a character may appear.
struct SpawnPoint {
    // Where the character's feet go, in metres, Y up.
    Vec3 feet;
    // Direction the character looks: rotation about +Y in radians, 0 looks along -Z.
    float yaw = 0.0F;
    [[nodiscard]] bool operator==(const SpawnPoint&) const = default;
};

// The loaded map's spawn points, in a fixed order. Empty until a map is loaded.
struct SpawnPoints {
    std::vector<SpawnPoint> points;
};

// A place of the map where something to pick up appears.
struct PickupSpot {
    // Unique in the map; lowercase, digits and `_`.
    std::string name;
    // What belongs here (`health`, `weapon`): the game says what each kind holds.
    std::string kind;
    // The ground under it, in metres, Y up.
    Vec3 feet;
    [[nodiscard]] bool operator==(const PickupSpot&) const = default;
};

struct PickupSpots {
    std::vector<PickupSpot> spots;
};

// A place of the map where a monster lives: it appears here, returns here when it gives up a chase and comes back
// here after its respawn time.
struct MonsterSpot {
    std::string name;
    // Which monster (an id of the game's monster data).
    std::string kind;
    Vec3 feet;
    float yaw = 0.0F;
    [[nodiscard]] bool operator==(const MonsterSpot&) const = default;
};

struct MonsterSpots {
    std::vector<MonsterSpot> spots;
};

// A place of the map where a dungeon chest stands.
struct ChestSpot {
    std::string name;
    // Which kind of chest (the game says what each kind holds).
    std::string kind;
    Vec3 feet;
    float yaw = 0.0F;
    [[nodiscard]] bool operator==(const ChestSpot&) const = default;
};

struct ChestSpots {
    std::vector<ChestSpot> spots;
};

}  // namespace retreat::gameplay_api
