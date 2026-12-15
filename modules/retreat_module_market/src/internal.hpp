// Shared by the market sources (not a public header).
#pragma once

#include <cstdint>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_module_market/module.hpp"

namespace retreat::modules_market {

// Commands, systems and the purchase sound of the module; each is registered by install_market.
engine_api::CommandResult open_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult close_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult price_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult offer_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult list_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_listings_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_listed_command(engine_api::World& world, const engine_api::CommandArgs& args);
void run_clock(engine_api::World& world);
void buy_taken_copies(engine_api::World& world);
void close_when_away(engine_api::World& world);
void refresh_windows(engine_api::World& world);
void show_panel_at_market(engine_api::World& world);

// Counts a purchase of `item` through market window `window` (where the game is decided).
void count_purchase(engine_api::World& world, const gameplay_api::ContainerId& window, gameplay_api::ItemUid item);
// Plays the purchase sound when this machine's player's market window counts a new purchase.
void play_purchase_sounds(engine_api::World& world);

// On a market window entity (this machine only, not sent): the purchases this machine has already heard. Losing it can
// only miss a sound, never repeat one (the sound's id is the bought item).
struct PurchasesHeard {
    std::uint32_t count = 0;
};

// Which listing a display copy shows (server only).
struct ListingCopy {
    gameplay_api::ItemUid listing;
};

// Ticks since the module was installed, for the window refresh (server only, not rolled back).
struct RefreshTicks {
    std::uint64_t count = 0;
};

}  // namespace retreat::modules_market
