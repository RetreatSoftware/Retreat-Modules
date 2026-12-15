// Rocket launcher for every player: fire rate, magazine, reload, flying rockets, blast damage (port of
// retreat_module_projectile_launcher/src/lib.rs).
//
// One rocket:
// 1. `send_input` (this machine's player only): while `launcher_fire` is held and the weapon is ready it aims at what
//    the center of the camera shows and issues `launcher.fire <yaw> <pitch>`.
// 2. The command runs on the shooter's client at once (prediction) and on the server. It uses a round, writes
//    PlayerFired and creates the rocket at the eyes with spawn_predicted, so the engine merges both entities.
// 3. `fly_rockets` moves every rocket each tick and explodes it on what it meets (not its owner, not the dead) or at
//    the end of its life. There is no lag compensation: shooters lead.
// 4. Only where the simulation is authoritative (a server or a game without a network) an explosion writes
//    DamageRequested: full on a direct hit, falling off with the distance to the body (blast_damage), nothing behind a
//    wall, reduced for the owner. Health decides what it does.
// 5. The explosion's look is one VisualEffect (shown once, replays included); the rocket stays a few ticks, then is
//    removed. MatchRestarted removes every rocket.
//
// Numbers: LauncherConfig. Rolled-back state: the launcher's entry in the contract's Weapons, LauncherState and one
// Rocket plus NetPose per rocket.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_projectile_launcher {

// Adds the launcher. Insert a LauncherConfig first to change the numbers.
void install_projectile_launcher(engine_api::App& app);

}  // namespace retreat::modules_projectile_launcher
