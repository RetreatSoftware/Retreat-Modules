// Health module: damage, death, spawn protection and respawn. The server decides; clients run the same systems as
// prediction and are corrected by the engine.
//
// - Every PlayerId entity gets Health and spawn protection. Firing (PlayerFired) ends the protection at once.
// - HealRequested (a used item) restores hit points of the living.
// - DamageRequested removes hit points unless the target is dead or protected, or the match is finished. The last
//   point sends PlayerDied, starts the respawn timer and makes the body Intangible (walked through, ignored by casts)
//   until the respawn.
// - After the delay, and for everyone on MatchRestarted, a player has full health again and PlayerRespawned names the
//   spawn point: the one farthest from the nearest living player. Without spawn points (no map) the player respawns
//   where it is.
// - A living player below the fall-out height dies (cause World).
// - Moving a character to its spawn point belongs to the module that owns the character (it reads PlayerRespawned).
//   This module moves only its own dummies (HealthDummy), which have no physics body.
//
// Numbers: HealthConfig. All state is in net state components, so it rolls back and replicates.
#pragma once

#include "retreat_engine_api/app.hpp"
#include "retreat_module_health/components.hpp"
#include "retreat_module_health/config.hpp"

namespace retreat::modules_health {

// Adds the health rules and commands. Insert a HealthConfig first to change the numbers (FatalError naming the field
// when it is invalid).
void install_health(engine_api::App& app);

}  // namespace retreat::modules_health
