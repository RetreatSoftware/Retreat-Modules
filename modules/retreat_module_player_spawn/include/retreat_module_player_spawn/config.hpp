// The numbers of `player_spawn`. Insert before install_player_spawn to change them (the same on server and clients).
#pragma once

#include <cstddef>

#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_player_spawn {

struct PlayerSpawnConfig {
    // Spawn a character when a client joins (the arena). Off: when its player starts playing a saved character (the
    // crawler).
    bool spawn_on_join = true;
    // How often the places of played characters are saved (placeholder number).
    float autosave_seconds = 30.0F;
    // How long a saved character's body stays in the world after its player stops playing it outside a safe area
    // (linger.cpp; 0: never). Placeholder number.
    float linger_seconds = 60.0F;
    // Most character bodies at once, lingering ones included (a crawler world holds more players than an arena match;
    // the world's online cap is placeholder config).
    std::size_t max_bodies = gameplay_api::max_players;
};

}  // namespace retreat::modules_player_spawn
