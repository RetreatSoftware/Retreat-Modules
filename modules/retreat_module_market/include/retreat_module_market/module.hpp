// Market (crawler plan, phase 5; port of the Rust `retreat_module_market`): players sell to each other through a market
// in the city. Decided with the user: listings work while the seller is offline; the market is used at a market spot in
// the city; buyers pay with carried gold or the safe balance; the seller's proceeds go into their safe balance (the
// account's, shared by all its characters).
//
// - Where: at a market spot (the map's ServiceSpots of kind market_spot_kind) in a safe area; the "Market" panel shows
//   there (open, close, the listing price).
// - Listings are records of the world's market (`market/<world>`, part `l<uid>`, one per item, listing_record): the
//   item in the contract's container format, the seller (account, character, name), the price and the market second it
//   ends (MarketConfig::listing_seconds). Nothing of a listing lives in the seller's session, so it sells while the
//   seller is offline and survives a server restart.
// - Listing (type a price in the panel's field and press Enter: `market.price <gold>`, this machine's choice; then drop
//   a bag item on the market window: `market.offer <uid> <x> <y> <0|1>`, which sends `market.list <uid> <price>`): the
//   seller pays the listing fee (listing_fee: MarketConfig::fee_percent of the asking price, rounded up; decided with
//   the user 2026-11-28: paid when listing and kept whether or not it sells), carried gold first, the safe balance for
//   the rest; the item leaves the bag, the fee is paid and the listing is written in one atomic batch (the listing only
//   if absent). Gold is not listed; at most MarketConfig::max_listings per character.
// - The market window (`market.open`): the container `market/<character>` of the contract's kind Market (not saved), a
//   display copy per offered listing (listing_offered), each with its price and seller (the contract's ShopPrice); read
//   again every MarketConfig::refresh_seconds. It closes on `market.close`, when the character walks away or stops
//   playing.
// - Buying (dragging a copy into the bag; the contract's ShopTakeRequested): in one atomic batch the listing is removed
//   (only if unchanged), the item (its own uid) goes into the buyer's bag, the buyer pays automatically (carried gold
//   first, the safe balance for the rest) and the whole price goes into the seller account's balance (only if that
//   record is unchanged). Two buyers at once: the second finds it gone.
// - Taking back: a listing of the buyer's own account dragged into the bag comes back free (the fee is not returned).
// - Ended listings go back to the seller account's town chest by themselves (the contract's deliver_to_town_chest: the
//   listing removed and the chest written in one atomic batch, below the chest's lowest item), checked every
//   MarketConfig::refresh_seconds.
// - The market clock (MarketClock): seconds of market time, saved in `market/<world>` part `clock` every
//   MarketConfig::clock_save_seconds, so listing ends survive restarts (up to that much time is lost on a crash).
// - Sound (crawler phase 6): MarketConfig::purchase_sound (default empty: silent), heard by the buyer only, the same
//   everywhere, when a buy succeeded (not when taking one's own listing back; the synced, private MarketPurchases on
//   its window; sounds.cpp).
//
// Refusals are the player's item notice, never errors (except without a playing character). Assertions (this machine's
// player): `assert.market_listings <count>` (copies in its market window), `assert.market_listed <base> <gold>`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_market {

// The ServiceSpots kind of a market spot.
inline constexpr std::string_view market_spot_kind = "market";
// The panel shown at a market spot.
inline constexpr std::string_view panel_id = "market";
// The data version of a listing record and of the clock record.
inline constexpr std::uint32_t listing_record_version = 1;
// The part of the market clock.
inline constexpr std::string_view clock_part = "clock";

// Placeholder numbers (the game inserts its own before installing the module).
struct MarketConfig {
    // Percent of the asking price the seller pays when listing (kept whether or not it sells).
    std::uint64_t fee_percent = 5;
    // How long a listing is offered to others.
    float listing_seconds = 48.0F * 3600.0F;
    // The most listings one character has at once.
    std::size_t max_listings = 10;
    // The highest price.
    std::uint64_t max_price = 1'000'000;
    // How often an open market window is read again.
    float refresh_seconds = 1.0F;
    // How often the market clock is saved.
    float clock_save_seconds = 60.0F;
    // Columns of the market window.
    std::uint32_t columns = 8;
    // The base of carried gold (never listed).
    std::string gold_base = "gold";
    // A buy succeeded, heard by the buyer (empty: silent).
    std::optional<gameplay_api::SoundCue> purchase_sound;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

// Market time (server only): seconds since the world's market began, read from and saved to its record.
struct MarketClock {
    // Whether the saved clock was read.
    bool loaded = false;
    double seconds = 0.0;
    // Market seconds when it was last saved.
    double saved_at = 0.0;

    // The whole market second now.
    [[nodiscard]] std::uint64_t now() const {
        return static_cast<std::uint64_t>(seconds);
    }
};

// The listing price this machine's player chose (UI state of this machine).
struct MarketListingPrice {
    std::optional<std::uint64_t> gold;
};

// One item for sale (record `market/<world>` part `l<uid>`).
struct Listing {
    // The listed item (its uid is the listing's id).
    gameplay_api::GridItem item;
    gameplay_api::AccountId seller_account;
    gameplay_api::CharacterId seller_character;
    std::string seller_name;
    std::uint64_t price = 0;
    // Market-clock second at which it stops being offered (then it goes back to the seller's town chest).
    std::uint64_t expires_at = 0;

    [[nodiscard]] bool operator==(const Listing&) const = default;
};

// The record owner of a world's market: `market/<world>`.
[[nodiscard]] std::string market_record_owner(const gameplay_api::GameWorld& world);
// The part of the listing of item `uid`: `l<uid>`.
[[nodiscard]] std::string listing_part(gameplay_api::ItemUid uid);
// The item uid of a listing part (empty: not a listing).
[[nodiscard]] std::optional<gameplay_api::ItemUid> listing_uid(std::string_view part);
// The record data of a listing: the contract's container format (`items`, one item) plus the seller, the price and
// the end.
[[nodiscard]] engine_store::Json listing_record(const Listing& listing);
// A listing from its record data.
[[nodiscard]] std::expected<Listing, std::string> listing_from_record(const engine_store::Json& data);
// The fee a seller pays to list at `price` with a fee of `fee_percent`, rounded up so every listing with a fee costs at
// least 1 gold. Pure.
[[nodiscard]] std::uint64_t listing_fee(std::uint64_t price, std::uint64_t fee_percent);
// Whether `listing` is offered at market second `now` (to everyone, its seller included, who may take it back while it
// is). Pure.
[[nodiscard]] bool listing_offered(const Listing& listing, std::uint64_t now);

// On a market window (shared, private to its player): the purchases made through it and the uid of the last item
// bought.
struct MarketPurchases {
    std::uint32_t count = 0;
    gameplay_api::ItemUid last_item;

    static constexpr engine_api::NetStateInfo net{.id = "market.purchases"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
        field("last_item", self.last_item);
    }
    [[nodiscard]] bool operator==(const MarketPurchases&) const = default;
};

// Adds the market and the `market.*` commands (the manifest's `plugin`).
void install_market(engine_api::App& app);

}  // namespace retreat::modules_market
