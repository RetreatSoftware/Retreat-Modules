// Progression (crawler plan phase 3): experience, levels, stats and classes.
//
// Decided with the user: killing monsters and opening chests give experience; every level gives small stat gains
// automatically (players never assign points); an **Adventurer** phase (no class) lasts until level
// ClassCatalog::choose_at_level (10), where the player chooses a class and gets its first ability; more abilities come
// at 15, 20 and 25; 30 and 60 exist as data, switched off. Level, experience and class survive death (they are saved).
//
// Where the game is decided, every tick:
// 1. A playing character's body gets its saved CharacterProgress (record part `progression` of `character/<id>`:
//    level, experience, class; level 1 for a new one).
// 2. Every XpAwarded of the tick (progress set) adds experience; each time it reaches the next level's need (the pure
//    gain_xp, XpCurve) the level rises, up to ProgressionConfig::max_level. A change is saved at once.
// 3. Stats: the contract's pure derive_stats from the level, the class's gains, the equipped items' stat affixes
//    (gear_stats) and the body's ActiveBuffs, with ProgressionConfig::stat_rules; written as CharacterStats (pools,
//    power). Also the contract's CharacterLevel (equipment's level requirement) and KnownAbilities (the class's
//    enabled abilities up to the level, unlocked_abilities).
//
// Sound (crawler phase 6): ProgressionConfig::level_up_sound (default none: silent), heard by the player who rose, the
// same everywhere, from the synced level (sounds.cpp).
//
// Clients only show: everything above is shared state. A "Choose your class" panel (one button per class of the data)
// shows while this machine's character may choose.
//
// Commands (player requests, routed to the server): `progression.choose_class <class>` (at the choosing level, once),
// `progression.test_xp <amount>` (clients may send it only with ProgressionConfig::test_commands, which also shows a
// test panel). Assertions: `assert.progress <entity> <level> <xp>`, `assert.class <entity> <class|none>`,
// `assert.stats <entity> <str> <agi> <int> <vit>`, `assert.knows <entity> <ability>`. Readouts: `hud_3_progress`
// ("Level 3 Adventurer   XP 40 / 120") and `hud_4_stats`.
#pragma once

#include <cstdint>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_module_progression/config.hpp"
#include "retreat_module_progression/xp.hpp"

namespace retreat::modules_progression {

// This module's record part (and id).
inline constexpr std::string_view progress_record_part = "progression";
// The data version of the record.
inline constexpr std::uint32_t progress_record_version = 1;
// The HUD widget of this machine's level and experience.
inline constexpr std::string_view progress_widget = "hud_3_progress";
// The HUD widget of this machine's stats.
inline constexpr std::string_view stats_widget = "hud_4_stats";

// Adds progression. Insert a ProgressionConfig and the game's ClassCatalog and AbilityCatalog first (FatalError naming
// the field when the config is invalid).
void install_progression(engine_api::App& app);

}  // namespace retreat::modules_progression
