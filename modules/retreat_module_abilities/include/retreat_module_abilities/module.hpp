// Abilities (crawler plan phase 3; port of `lib.rs`): data-defined abilities built from the contract's generic effects
// (AbilityEffect), decided with the user (mana for spells, plus cooldowns; a class brings abilities at 10, 15, 20 and
// 25). Which abilities a character has is the contract's KnownAbilities (written by progression); what they do is the
// game's AbilityCatalog.
//
// Casting: the keys 1 to 4 (actions `ability_1`..`ability_4`, command `abilities.slot <n>`) pick the n-th known ability
// of this machine's character, aim where the screen's center shows and issue
// `abilities.cast <ability> <yaw> <pitch> <view_tick>` (sent and predicted). The command checks the caster is alive,
// knows the ability, its cooldown is over and it can pay the ability's mana and stamina; then it pays, starts the
// cooldown (in the contract's AbilityCooldowns, so a HUD can show them), counts it in the contract's ShownActions (the
// cast or buff animation starts) and keeps it in PendingCast until its effect time (the contract's
// AttackTiming::cast_seconds or buff_seconds; default 0: at once; a caster that dies or takes damage first loses it).
// Nothing starts while the caster reels from a hit (contract HitStun, the user's rule 2026-12-09). Then, from where the
// caster stands along the aim it sent, it does the effect:
// - Strike: a swing in front (the combat kit's lag-compensated arc), damage by melee power;
// - Burst: everything the caster may hurt within the radius, damage by spell power;
// - Bolt: a flying contract Projectile (source Ability), damage by spell power;
// - Heal: the caster's hit points, scaled by spell power (also predicted);
// - Buff: a contract Buff on the caster's ActiveBuffs (renewed by casting again; counted down every tick, removed at
// 0),
//   which progression adds to the stats;
// - Dash: a contract ForcedMotion forward, which character movement follows.
//
// A cast cancels the caster's sprint (contract StopSprint; decided with the user 2026-11-28). Hits are judged only
// where the game is decided; health applies them. Commands: `abilities.cast` (from clients), `abilities.slot <1-4>`
// (this machine), assertions `assert.ability_casts <entity> <count>`, `assert.buff <entity> <stat> <amount>`. Readout
// `hud_5_abilities`: each known ability with its key and cooldown.
#pragma once

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_module_abilities/state.hpp"

namespace retreat::modules_abilities {

// How many ability keys there are (`ability_1`..).
inline constexpr std::size_t ability_slots = gameplay_api::ability_key_count;

// The HUD widget of this machine's ability bar.
inline constexpr const char* abilities_widget = "hud_5_abilities";

// Placeholder numbers (insert before installing the module to change).
struct AbilitiesConfig {
    // Radius of a strike's swept balls.
    float strike_radius = 0.3F;
    // How long stamina rests after an ability that costs stamina.
    float stamina_rest_seconds = 0.8F;
    [[nodiscard]] bool operator==(const AbilitiesConfig&) const = default;
};

// Adds abilities. Insert an AbilitiesConfig and the game's AbilityCatalog first.
void install_abilities(engine_api::App& app);

}  // namespace retreat::modules_abilities
