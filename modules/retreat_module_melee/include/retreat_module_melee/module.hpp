// Melee (crawler plan phase 3; port of `lib.rs`): free-aim swings and shield blocks, decided with the user
// (one-handed melee with a shield that blocks, two-handed melee; hits are what a swing physically touches; attacks
// cost stamina).
//
// One swing:
// 1. `send_input` (this machine's player): while `melee_attack` (left mouse) is held, or after it was pressed during
//    the running combo step (the press is remembered), the main hand holds a melee weapon or nothing (bare hands:
//    MeleeConfig::fists), a swing may start (no step running, or inside the chain window: next_step), the guard is down
//    and there is stamina for it, it aims at what the center of the screen shows and issues
//    `melee.swing <yaw> <pitch> <view_tick>` (sent to the server and predicted). A bow or staff in the main hand is the
//    `ranged` module's.
// 2. The command checks again (alive, weapon, a swing may start, guard down), spends the weapon's stamina
//    (WeaponProfile::cost, when the body has Vitals), starts the combo step (combo.hpp: steps chain when the button is
//    pressed or held in time, chained wind-ups are faster, the long recovery comes after the last step, the last of a
//    combo deals MeleeCombo::finisher_damage_percent), counts the swing in MeleeState and the contract's ShownActions
//    (the step's animation starts: its clip's part before the hit plays over the wind-up, the rest over the long
//    recovery) and keeps it pending until its hit time (the end of the step's wind-up). A swinger that dies, raises the
//    guard or takes damage first loses the swing and its combo.
// 3. At the hit time, where the game is decided, it casts the arc against everything as the attacker saw it (its view
//    tick moved on by the delay: the combat kit's swing_hits): one-handed MeleeConfig::one_handed_arc_degrees,
//    two-handed MeleeConfig::two_handed_arc_degrees, the weapon's reach, damage scaled by the step and by the body's
//    melee power (CharacterStats). Health judges the hits (area rules, guards). Nothing is drawn for the arc: the
//    animation is the look.
//
// Movement (the combo, 2026-12-08): the swinger cannot move from a step's start until it ends (contract AttackSlow at
// 0% for the step's wind-up and long recovery; a chained step replaces it with its own); a swing started while
// sprinting cancels the sprint (contract StopSprint). A cancelled swing frees the swinger at once.
//
// Blocking: while `melee_block` (right mouse) is held with a shield in the off hand, the body's contract Guard is
// raised (`melee.guard 1`): hits from within MeleeConfig::guard_arc_degrees in front are blocked for
// MeleeConfig::stamina_per_block each; holding the guard drains MeleeConfig::guard_stamina_per_second; without
// stamina, the guard drops. No swing while the guard is up; raising it ends a combo.
//
// Hit stun (the user's rule, 2026-12-09): while the body has an active contract HitStun no swing and no guard starts
// (`melee.swing` and `melee.guard 1` are refused, this machine's buttons send nothing and a press then is not kept for
// later) and a raised guard drops.
//
// Sound (crawler phase 6): MeleeConfig::swing_sound (default none: silent) is heard from the swinger on every machine
// when its synced swing count rises.
//
// Commands: `melee.swing`, `melee.guard <0|1>` (both from clients), `assert.melee_swings <entity> <count>` (started),
// `assert.melee_landed <entity> <count>` (reached their hit time), `assert.melee_step <entity> <step|none>` (the combo
// step running, 1 first), `assert.melee_ready <entity>` (a swing would start now), `assert.guard <entity> <up|down>`.
// Readout `hud_6_combat` (the weapon, "Shield up") and a crosshair while a melee weapon (or nothing) is held.
#pragma once

#include "retreat_engine_api/app.hpp"
#include "retreat_module_melee/combo.hpp"
#include "retreat_module_melee/config.hpp"
#include "retreat_module_melee/state.hpp"

namespace retreat::modules_melee {

// The HUD widget of this machine's weapon and guard.
inline constexpr const char* combat_widget = "hud_6_combat";
// The crosshair while a melee weapon (or nothing) is held.
inline constexpr const char* crosshair_widget = "melee_crosshair";

// Adds melee. Insert a MeleeConfig first to change the numbers (FatalError naming the field when it is invalid).
void install_melee(engine_api::App& app);

}  // namespace retreat::modules_melee
