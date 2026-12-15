// Creating characters.
#pragma once

#include <cstdint>
#include <expected>
#include <string>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::modules_player_spawn {

enum class SpawnErrorCode : std::uint8_t { NoSpawnPoint, NameTaken, Full };

// Why a character cannot exist.
struct PlayerSpawnError {
    SpawnErrorCode code = SpawnErrorCode::NoSpawnPoint;
    std::string message;
};

// Spawns the character `name` of `player` with its feet at `spawn`, looking its way; returns the body. The limit is
// PlayerSpawnConfig::max_bodies (without that resource: max_players).
[[nodiscard]] std::expected<engine_api::Entity, PlayerSpawnError> spawn_character_named(engine_api::World& world,
                                                                                        gameplay_api::PlayerId player,
                                                                                        gameplay_api::SpawnPoint spawn,
                                                                                        const std::string& name);

// Spawns `player_<id>` at the spawn point farthest from the other characters.
[[nodiscard]] std::expected<void, PlayerSpawnError> spawn_character(engine_api::World& world,
                                                                    gameplay_api::PlayerId player);

}  // namespace retreat::modules_player_spawn
