// World loot: a player opens the contract LootPile in reach (a monster's drop, a dungeon chest, a corpse) and takes its
// items. Port of the Rust `retreat_module_world_loot`.
//
// - Opening is a channel outside the safe areas (the user's rule 2026-12-02): `loot.open` (key F toggles with
//   `loot.use`, silent with no pile in reach since F is every interaction module's key; or the "Loot" panel's button)
//   starts the contract's Channel for chest_seconds / drop_seconds / corpse_seconds and the window opens when it
//   completes; moving, a hit, an attack, dying, pressing again or the pile going or being taken cancels it. Piles
//   inside a safe area open at once. Opening (a player request routed to the server): the nearest pile whose reach
//   covers the character's feet, not open for someone else. Its items (LootPileContents, server only) appear in the
//   character's container `loot/<character>` (kind Loot, `columns` wide with as many rows as they need), saved like
//   every container (record part `world_loot` of the character, or the pile's own record when it has a LootPileRecord:
//   a corpse) in one atomic transaction; items get their unique ids then. The pile is marked open for the character
//   (LootPile::opened_by) and LootPileOpened tells the pile's owner.
// - Taking is the usual drag into the bag (`bag.put`, one atomic move of both containers); dropping onto the window
//   (`loot.put`) puts an item back.
// - While open, the pile's contents follow the window every tick. It closes on `loot.close`, when the character walks
//   beyond close_reach_factor times the reach, dies or stops playing, or when the pile goes; what is left stays in the
//   pile.
// - Looks: a chest is a box (lighter while it holds something), a drop a small glowing box, a corpse a flat one.
// - Sound: take_sound (default none), heard by the player who takes an item out of a loot window.
//
// The module that makes a pile owns its life (a drop vanishes when empty, a chest refills).
// Assertions: `assert.loot_open`, `assert.loot_closed` (this machine's player), `assert.loot_piles <count>`,
// `assert.loot_items <pile> <count>`.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_world_loot {

// This module's record part (and id).
inline constexpr std::string_view loot_record_part = "world_loot";

// Placeholder numbers (insert before installing the module to change).
struct WorldLootConfig {
    std::uint32_t columns = 6;
    // The fewest rows a loot window has.
    std::uint32_t min_rows = 4;
    // An open pile closes when the character is farther than this many times its reach.
    float close_reach_factor = 1.5F;
    // How long opening a chest is channeled outside the safe areas (0: at the press).
    float chest_seconds = 3.0F;
    // The same for a monster's drop.
    float drop_seconds = 1.5F;
    // The same for a corpse.
    float corpse_seconds = 4.0F;
    // How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    float cancel_move_metres = 0.3F;
    // An item taken out of a loot window, heard by its taker (empty: silent).
    std::optional<gameplay_api::SoundCue> take_sound{};
    [[nodiscard]] bool operator==(const WorldLootConfig&) const = default;
};

// Installs the module (the manifest's `plugin`). Throws FatalError on an invalid WorldLootConfig.
void install_world_loot(engine_api::App& app);

}  // namespace retreat::modules_world_loot
