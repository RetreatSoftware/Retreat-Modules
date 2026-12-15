// Loot: things on the ground (port of retreat_module_loot/src/lib.rs). The server decides everything; clients are told
// (the pickups are shared state), count their timers down and draw them.
//
// - At every spot of the map's PickupSpots whose kind the config knows stands a pickup (`pickup/<spot>`). Taken, it
//   comes back after its kind's delay.
// - Walking over a pickup (horizontally within `reach`, on its ground) takes it if the player lives and can store at
//   least one of its items (Inventory::room_for): what fits is granted (GrantRequested). Players are served in id
//   order, pickups in name order.
// - What a player loses on death (ItemsLost) lies there (`drop/<player>/<n>`) for a while; a taker gets what fits and
//   the rest stays.
// - What a player took is written to its LastPickup; every machine plays that kind's sound.
// - A new match puts every spot back and removes the drops. Nothing is picked up while a match shows its result.
//
// Without an inventory module nobody can take anything. Numbers and contents: LootConfig. Rolled-back state: Pickup and
// NetPose per pickup.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_loot {

// A pickup floats this far above its ground.
inline constexpr float hover_height = 0.5F;

// Adds the loot. Insert the ItemCatalog and a LootConfig first.
void install_loot(engine_api::App& app);

}  // namespace retreat::modules_loot
