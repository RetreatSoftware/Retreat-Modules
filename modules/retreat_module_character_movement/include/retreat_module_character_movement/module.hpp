// Character movement (port of `retreat_module_character_movement`): walk, sprint, jump and dash for every player with
// an upright character body (PhysicsBodyKind::Character). Server-authoritative and predicted.
//
// One tick:
//  1. send_input (this machine's player only) turns held keys, axes and mouse movement into the tick's PlayerInput.
//     A network client queues it as a `movement.input` line, which the engine runs on the client (prediction), on the
//     server and in replays. Without a network it is stored directly.
//  2. move_characters (every player, in name order) sets the body's velocity with the pure rule step_movement. The
//     engine's stepping (CharacterStepping) then walks it over stairs and slopes and reports the ground. The dead do
//     not steer.
//     Stamina (only for a body with the contract's Vitals): a sprint drains sprint_stamina_per_second while the
//     character moves and needs stamina left; the dash (the dodge: a fast move, no invulnerability) costs
//     dash_stamina and does not start without it. Both pause regeneration for stamina_rest_seconds.
//     Forced motion: while a body has a ForcedMotion with ticks left (an ability's dash), it moves at that velocity.
//     Attacks slow: while a body has an AttackSlow with ticks left, it walks at that percent of its speed and cannot
//     sprint; the count goes down here. A StopSprint on the body ends the sprint until the sprint button is let go and
//     pressed again. Every tick Sprinting says whether the body sprints. At 0% the body is held still: no slide, no
//     steering, no jump and no dash (a dash in progress ends); in the air it still falls.
//     Hit stun: while a body has an active HitStun it is held still the same way, cannot sprint, and forced motion in
//     progress ends.
//  3. A player that respawned (PlayerRespawned) is teleported to its spawn point, facing its way.
// All run after the gameplay sets, so the tick's spawns, deaths and respawns are known.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_character_movement {

// The axis that is -1 left to 1 right.
inline constexpr const char* strafe_axis = "movement_strafe";
// The axis that is -1 back to 1 forward.
inline constexpr const char* advance_axis = "movement_advance";

// Adds character movement. Insert a MovementConfig first to change the numbers.
void install_character_movement(engine_api::App& app);

}  // namespace retreat::modules_character_movement
