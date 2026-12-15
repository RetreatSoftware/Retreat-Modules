// Inventory: what every player carries (port of retreat_module_inventory/src/lib.rs). The server decides; clients run
// the same systems as prediction and are corrected by the engine.
//
// - Every PlayerId entity gets an Inventory holding the starting loadout.
// - GrantRequested (a pickup, or `inventory.grant`) adds what fits to a living player.
// - `inventory.use <item>` (client allowed) uses one of a usable item: a health kit writes HealRequested. Refused for
//   the dead, in a finished match, without the item, and when it would do nothing (full health). `inventory_use` (E)
//   uses the first usable item carried.
// - Each use counts up the player's ItemUses; every machine plays use_sound for it.
// - A death empties the inventory and says what was lost (ItemsLost, where).
// - A new life (PlayerRespawned) and a new match (MatchRestarted) reset it to the loadout.
//
// Items are the game's ItemCatalog; ammunition is taken out by the weapon modules. Numbers: InventoryConfig and the
// catalog. Rolled-back state: the contract's Inventory. It is not private to its player (as in the Rust build).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_inventory {

// Adds the inventory. Insert the ItemCatalog and an InventoryConfig first.
void install_inventory(engine_api::App& app);

}  // namespace retreat::modules_inventory
