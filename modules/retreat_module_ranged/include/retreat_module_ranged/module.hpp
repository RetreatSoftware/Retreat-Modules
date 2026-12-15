// Ranged (crawler plan phase 3; port of `lib.rs`): bows and staffs, decided with the user (free aim; bows cost
// stamina, spells with a staff cost mana; the staff's attack is a bolt, a placeholder until the user decides
// otherwise).
//
// One shot:
// 1. `send_input` (this machine's player): while `ranged_attack` (left mouse) is held with a bow or a staff in the main
//    hand, the weapon ready and the stamina (bow) or mana (staff) there, it aims at what the center of the screen shows
//    and issues `ranged.shoot <yaw> <pitch>`.
// 2. The command checks again, spends the weapon's cost (WeaponProfile::cost), starts the cooldown, counts the attack
// in
//    the contract's ShownActions (the draw animation starts) and keeps the shot pending until its release time (the
//    contract's AttackTiming share of the attack time; the default 0 releases at once; a shooter that dies or takes
//    damage first loses the shot). No shot starts while the shooter reels from a hit (contract HitStun).
//    Then, from where the shooter stands along the aim it sent, it makes a contract Projectile (source Ranged) with the
//    engine's spawn_predicted (under the command's input tick plus the delay), so the shooter sees it at that moment:
//    an arrow (RangedConfig::arrow_speed) or a bolt (bolt_speed), flying the weapon's reach, damage scaled by the
//    body's ranged power (bow, agility) or spell power (staff, intelligence).
// 3. Every machine flies it (the combat kit's fly_projectiles): it stops at the first body it meets; where the game is
//    decided, that hit goes to health (area rules, guards).
//
// Movement (decided with the user 2026-11-28): a shot started while sprinting cancels the sprint (contract StopSprint)
// and happens; a shot slows the shooter to RangedConfig::draw_slow_percent of its speed for draw_slow_seconds (contract
// AttackSlow).
//
// Sounds (crawler phase 6): RangedConfig::bow_sound and bolt_sound (default none: silent) are heard from the shooter on
// every machine when its synced shot count rises (RangedState::bolts tells a bolt from an arrow).
//
// Commands: `ranged.shoot <yaw> <pitch>` (from clients), `assert.ranged_shots <entity> <count>`,
// `assert.projectiles <count>` (this module's in flight). Readout `hud_7_ranged` and a crosshair while a bow or staff
// is held.
#pragma once

#include "retreat_engine_api/app.hpp"
#include "retreat_module_ranged/config.hpp"
#include "retreat_module_ranged/state.hpp"

namespace retreat::modules_ranged {

// The HUD widget of this machine's bow or staff.
inline constexpr const char* ranged_widget = "hud_7_ranged";
// The crosshair while a bow or staff is held.
inline constexpr const char* crosshair_widget = "ranged_crosshair";

// Adds ranged weapons. Insert a RangedConfig first to change the numbers (FatalError naming the field when invalid).
void install_ranged(engine_api::App& app);

}  // namespace retreat::modules_ranged
