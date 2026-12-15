// Player spawning (port of `retreat_module_player_spawn`): one character per player, at a spawn point of the loaded
// map. Never add it together with the `players` module (both spawn `player_<id>`).
//
// Two ways, chosen by PlayerSpawnConfig::spawn_on_join:
//  - On join (the default, the arena): the server spawns a character when a client joins (NetClientJoined) and removes
//    it when it leaves (NetClientLeft, RemovePhysicsBody). Clients get it through the engine's replication.
//  - Saved characters (`spawn_on_join: false`, the crawler; characters.cpp): a character appears when its player starts
//    playing it (CharacterEntered, from the account module) at the place it was saved, carries PlayingCharacter, and
//    its place is saved on CharacterLeft, on a disconnect and every `autosave_seconds`; a takeover hands it to the new
//    connection. New characters start in the map's home area. A body that stops being played outside a safe area (a
//    disconnect or a logout in a dungeon) lingers (linger.cpp); in the city it leaves at once.
//  - Without a network: `spawn.solo <player>` spawns a character and makes it this machine's player (SoloPlayer).
//  - The character is `player_<id>` (a saved character's body is `character_<character id>_<n>`, numbered per
//    appearance, because a body that left keeps its name for the engine's rollback window and a character may come
//    back at once): PlayerId, LookAngles (facing the spawn point's way) and an upright capsule body. How it moves and
//    looks is up to other modules; this one adds only the engine's plain capsule look.
//  - The spawn point is the one farthest from the other characters.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_player_spawn {

// Adds player spawning and the `spawn.*` commands. Insert a PlayerSpawnConfig first to change the numbers.
void install_player_spawn(engine_api::App& app);

}  // namespace retreat::modules_player_spawn
