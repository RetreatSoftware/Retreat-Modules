// Crawler health (crawler plan phase 3): hit points for players and monsters, decided where the game is decided.
//
// A new module, not an extension of `health` (decided 2026-11-28 under the rule "a mechanics change is a new
// module"): the arena's `health` keys everything by PlayerId, runs respawn timers and match rules; the crawler hurts
// entities (monsters are not players), follows area rules and has no respawn timer. It declares conflicts = ["health"].
//
// Rules:
// - Every playing character's body (PlayingCharacter + PlayerId) gets the contract's Health (maximum from its
//   CharacterStats, else CrawlerHealthConfig::base_max_health) and CombatFaction::Player. A new maximum keeps the
//   missing hit points (Health::set_max). Monsters get theirs from the `monsters` module; any entity with Health and a
//   CombatFaction can be hit.
// - Every HitRequested (in the damage set, in the order written) is checked again: the target must be alive and the
//   attacker allowed (can_harm: no harm in a safe area, players hurt players only where PvP is on, monsters never hurt
//   monsters). A raised Guard facing the attack blocks it when the target has the guard's stamina cost (it is spent);
//   a blocked hit takes nothing. HitApplied reports each judged hit.
// - The last hit point writes CombatantDied (once) and makes a dead player Intangible. There is **no respawn timer**:
//   what happens to the dead is other modules' (monsters remove theirs; the crawler's `death_return` sends a player
//   home and writes the contract's ReviveRequested, on which this module gives full health back and removes
//   Intangible, in the respawned set). A test button heals and revives too.
// - Arrival protection (crawler phase 4): no hit lands on a body with the contract's Protection (given and ended by
//   the entry portals).
// - Recovery (decided with the user 2026-11-28): a player gets back only CrawlerHealthConfig::recovery_percent of what
//   it lost, very slowly (recovery_per_second), then it stops (HealthRecovery, shared so every machine recovers the
//   same); the rest needs healing (abilities, later consumables).
// - Hit stun (the user's rule, 2026-12-09): a hit that takes hit points from a player without killing it gives the
//   contract's HitStun for CrawlerHealthConfig::hit_stun_seconds (the game's hit reaction clip length; 0, the default:
//   none). It is counted down on every machine at the start of each tick's damage; another hit starts it again in
//   full. Monsters are never stunned (their own flinch rules are `monsters`'). What a stun forbids is the contract's
//   rule (HitStun), applied by the movement, weapon and ability modules.
// - Sounds (crawler phase 6): hit_sound, block_sound and death_sound (default none: silent), heard where they happen
//   on every machine from the synced CombatSoundCounts (sound_counts.hpp; a death with a killer is heard from the
//   killer).
//
// Commands: `crawler_health.hurt <entity> <amount>` (a hit from the world, for scripts), `crawler_health.test_heal` (a
// player request: full health and alive again; clients may send it only with CrawlerHealthConfig::test_commands),
// `assert.crawler_health <entity> <points>`, `assert.crawler_health_below <entity> <points>`,
// `assert.crawler_dead <entity>`, `assert.hit_stun <entity> <on|off>`. Readout: "Health 90 / 100" at the top right (HUD
// widget `hud_1_health`; the crawler readouts are ordered by their `hud_<n>_` ids).
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_module_crawler_health/config.hpp"
#include "retreat_module_crawler_health/recovery.hpp"
#include "retreat_module_crawler_health/sound_counts.hpp"

namespace retreat::modules_crawler_health {

// The HUD widget of this machine's health.
inline constexpr std::string_view health_widget = "hud_1_health";

// Adds crawler health. Insert a CrawlerHealthConfig first to change it (FatalError naming the field when invalid).
void install_crawler_health(engine_api::App& app);

}  // namespace retreat::modules_crawler_health
