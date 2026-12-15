// Grid inventory (crawler plan, phase 2): every playing character's bag, a grid of GridInventoryConfig::columns x
// rows cells, the same size for everyone (decided with the user: no backpacks; the size is placeholder config). Items
// take `W x H` cells and may be turned 90 degrees; stackable items (gold) stack up to their base's `max_stack`.
//
// The bag is the contract container `bag/<character>` (entity `container_bag_<character>`), opened with its saved
// items on the authoritative machine as soon as the character plays and removed when it stops; private to the owning
// player. Its items are saved in this module's record part `grid_inventory` of `character/<id>`, in the contract's
// container format, on every change (the contract's atomic item transaction).
//
// Commands (player requests, routed to the server):
//   bag.put <uid> <x> <y> <0|1>   the bag's drop: move an item there from any of the character's containers, or onto
//                                 a stack of the same kind
//   bag.split <uid> <amount>      a new stack of `amount` at the first free place
// Refusals are the player's item notice. Assertions (this machine's view): assert.bag_items <count>,
// assert.bag_quantity <base> <total>.
//
// Gold found is a carried item (a stack in the bag, lost on death) until the wallet module deposits it.
// The module conflicts with `inventory` (the arena's stack inventory): a game selects one.
#pragma once

#include <cstdint>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"

namespace retreat::modules_grid_inventory {

// This module's record part (and id).
inline constexpr std::string_view bag_record_part = "grid_inventory";

// The bag size (placeholder numbers; insert before installing the module to change).
struct GridInventoryConfig {
    std::uint32_t columns = 8;
    std::uint32_t rows = 5;
    [[nodiscard]] bool operator==(const GridInventoryConfig&) const = default;
};

// The bag of `character`.
[[nodiscard]] gameplay_api::ItemContainer bag_container(const GridInventoryConfig& config,
                                                        const gameplay_api::CharacterId& character);

// Adds bags and the `bag.*` commands. FatalError naming the field when the config is invalid.
void install_grid_inventory(engine_api::App& app);

}  // namespace retreat::modules_grid_inventory
