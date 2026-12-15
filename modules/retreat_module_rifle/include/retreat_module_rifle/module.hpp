// Hitscan rifle for every player: fire rate, magazine, reload, hits (port of retreat_module_rifle/src/lib.rs).
//
// One shot:
// 1. `send_input` (this machine's player only): while `rifle_fire` is held and the weapon is ready, it aims from the
//    eyes at what the center of the camera shows and issues `rifle.fire <yaw> <pitch> <view_tick>`. A network client
//    queues the line, which the engine runs on the client (prediction) and on the server.
// 2. The command checks that the player may shoot (alive, match running, ready), uses a round, writes `PlayerFired`
//    and records the shot (RifleShot: where it went), which every machine shows as a muzzle flash and a tracer
//    (tracer.hpp): the shooter at once, the others when the state arrives.
// 3. Only where the command is authoritative (a server or a game without a network) it casts the ray against the other
//    players **as the shooter saw them** (cast_ray_at) and writes DamageRequested. Health decides what the damage does.
// 4. DamageApplied of a shot raises the shooter's WeaponStatus::hits_landed, which reaches the shooter with the
//    replicated state (a HUD shows a hit marker).
//
// The dead neither shoot nor stop a shot. Ammo is refilled on PlayerRespawned. Numbers: RifleConfig. Rolled-back
// state: the rifle's entry in the contract's Weapons, RifleState and RifleShot. Rules shared with other weapons:
// retreat_weapon_kit.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_rifle {

// Adds the rifle. Insert a RifleConfig first to change the numbers.
void install_rifle(engine_api::App& app);

}  // namespace retreat::modules_rifle
