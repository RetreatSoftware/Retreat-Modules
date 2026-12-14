// Damage, death and respawn messages (port of `damage.rs`). The server decides all of them.
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::gameplay_api {

// What kind of thing hurt a player (kill feed, sounds, rules such as self-damage).
enum class DamageCause : std::uint8_t {
    Hitscan,     // an instant shot
    Projectile,  // a projectile hitting the player directly
    Blast,       // the area of an explosion
    World        // the world itself (falling out of the map)
};

// A player fired a weapon. Written by the weapon in the tick of the shot (it ends spawn protection).
struct PlayerFired {
    PlayerId player;
};

// "Hurt this player." Written by whatever deals damage; only the health module acts on it.
struct DamageRequested {
    PlayerId target;
    // Hit points to remove, already including range falloff or self-damage reduction.
    std::uint32_t amount = 0;
    // Empty for the world. Equal to `target` for self-damage.
    std::optional<PlayerId> attacker;
    DamageCause cause = DamageCause::World;
};

// Damage that really happened (not sent for hits on the dead or protected).
struct DamageApplied {
    PlayerId target;
    std::uint32_t amount = 0;
    std::optional<PlayerId> attacker;
    DamageCause cause = DamageCause::World;
    // Hit points left after this damage.
    std::uint32_t remaining = 0;
};

// A player lost their last hit point. Sent once per death.
struct PlayerDied {
    PlayerId victim;
    // Who dealt the last damage; empty for the world, equal to `victim` for a self-kill.
    std::optional<PlayerId> killer;
    DamageCause cause = DamageCause::World;
};

// A dead player is alive again at `spawn` with full health. Modules reset per-life state on it.
struct PlayerRespawned {
    PlayerId player;
    SpawnPoint spawn;
};

}  // namespace retreat::gameplay_api
