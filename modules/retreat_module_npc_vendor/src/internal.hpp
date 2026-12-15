// Shared by the npc_vendor sources (not a public header).
#pragma once

#include <expected>
#include <optional>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_module_npc_vendor/module.hpp"

namespace retreat::modules_npc_vendor {

// Commands, systems and the purchase sound of the module; each is registered by install_npc_vendor.
engine_api::CommandResult open_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult close_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult sell_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_open_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_closed_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_price_command(engine_api::World& world, const engine_api::CommandArgs& args);
void buy_taken_copies(engine_api::World& world);
void close_when_away(engine_api::World& world);
void show_panel_at_vendor(engine_api::World& world);

// Counts a purchase of `item` through shop window `shop` (where the game is decided).
void count_purchase(engine_api::World& world, const gameplay_api::ContainerId& shop, gameplay_api::ItemUid item);
// Plays the purchase sound when this machine's player's shop window counts a new purchase.
void play_purchase_sounds(engine_api::World& world);

// On a shop window entity (this machine only, not sent): the purchases this machine has already heard.
struct PurchasesHeard {
    std::uint32_t count = 0;
};

}  // namespace retreat::modules_npc_vendor
