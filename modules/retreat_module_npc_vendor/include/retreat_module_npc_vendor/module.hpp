// NPC vendor (crawler plan, phase 5; port of the Rust `retreat_module_npc_vendor`): a vendor in the city sells its
// stock and buys players' items. Decided with the user: buyers pay with carried gold or the safe balance; gold from
// selling goes into the safe balance (the account's, the contract's balance record).
//
// - Where: at a vendor spot (the map's ServiceSpots of kind vendor_spot_kind) in a safe area. The "Vendor" panel shows
//   there: open the shop, close it.
// - The shop window (`vendor.open`, a player request): the container `vendor/<character>` of the contract's kind Vendor
//   (not saved), holding a display copy of every NpcVendorConfig::stock entry with its price (the contract's
//   ShopPrice). It closes on `vendor.close`, when the character walks away or stops playing.
// - Buying: dragging a copy into the bag (the contract's ShopTakeRequested, read in gameplay_items_set): a new item
//   (new uid, the stock's base and rarity, no affixes, level requirement StockItem::level) goes where it was dropped
//   (or the first free place) and the price is paid automatically (decided with the user 2026-11-28): carried gold
//   first, the safe balance covers the rest; all in one atomic write (the contract's buy_into_bag). Stock is
//   unlimited.
// - Selling: dropping a bag item on the shop window (`vendor.sell <uid> <x> <y> <0|1>`): the item leaves the bag and
//   sell_price goes into the account's safe balance, in one atomic write (only if the balance record is unchanged:
//   every world shares it). Gold and items without a value are not bought.
// - Prices from item value (item_value, placeholders in the config): the base's value, times the rarity's percent,
//   plus NpcVendorConfig::affix_percent per rolled affix, times the quantity; the vendor sells at
//   NpcVendorConfig::buy_percent of it and buys at NpcVendorConfig::sell_percent.
// - Sound (crawler phase 6): NpcVendorConfig::purchase_sound (default empty: silent), heard by the buyer only, the same
//   everywhere, when a buy succeeded (the synced, private VendorPurchases on its shop window; sounds.cpp).
//
// Refusals are the player's item notice, never errors (except without a playing character). Assertions (this machine's
// player): `assert.vendor_open`, `assert.vendor_closed`, `assert.vendor_price <base> <gold>` (the shop shows a copy of
// that base at that price).
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_npc_vendor {

// The ServiceSpots kind of a vendor spot.
inline constexpr std::string_view vendor_spot_kind = "vendor";
// The panel shown at a vendor.
inline constexpr std::string_view panel_id = "npc_vendor";

// One thing the vendor sells.
struct StockItem {
    std::string base;
    std::string rarity;
    // The level requirement of what it sells.
    std::uint32_t level = 0;
};

// The vendor's stock, values and prices (placeholders: the game inserts its own before installing the module).
struct NpcVendorConfig {
    std::vector<StockItem> stock;
    // Gold value of one item of a base (a base not listed has no value).
    std::vector<std::pair<std::string, std::uint64_t>> base_values;
    // Percent of the base value an item of a rarity is worth (a rarity not listed: 100).
    std::vector<std::pair<std::string, std::uint64_t>> rarity_percent;
    // Percent of the value each rolled affix adds.
    std::uint64_t affix_percent = 10;
    // The vendor sells at this percent of the value.
    std::uint64_t buy_percent = 100;
    // The vendor buys at this percent of the value.
    std::uint64_t sell_percent = 40;
    // Columns of the shop window.
    std::uint32_t columns = 6;
    // The base of carried gold (never bought by the vendor).
    std::string gold_base = "gold";
    // A buy succeeded, heard by the buyer (empty: silent).
    std::optional<gameplay_api::SoundCue> purchase_sound;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

// What `item` is worth (empty: its base has no value, or it is gold). Pure.
[[nodiscard]] std::optional<std::uint64_t> item_value(const NpcVendorConfig& config,
                                                      const gameplay_api::GridItem& item);
// What the vendor asks for `item`. Pure.
[[nodiscard]] std::optional<std::uint64_t> buy_price(const NpcVendorConfig& config, const gameplay_api::GridItem& item);
// What the vendor pays for `item`. Pure.
[[nodiscard]] std::optional<std::uint64_t> sell_price(const NpcVendorConfig& config,
                                                      const gameplay_api::GridItem& item);

// On a shop window (shared, private to its player): the purchases made through it and the uid of the last item bought.
struct VendorPurchases {
    std::uint32_t count = 0;
    gameplay_api::ItemUid last_item;

    static constexpr engine_api::NetStateInfo net{.id = "npc_vendor.purchases"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
        field("last_item", self.last_item);
    }
    [[nodiscard]] bool operator==(const VendorPurchases&) const = default;
};

// Adds vendors and the `vendor.*` commands (the manifest's `plugin`).
void install_npc_vendor(engine_api::App& app);

}  // namespace retreat::modules_npc_vendor
