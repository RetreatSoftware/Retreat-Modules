// Gold and shops (port of `economy.rs`): what `wallet`, `town_chest`, `npc_vendor`, `market` and `direct_trade` share.
//
//  - The account's safe balance record (balance_key, read_balance, balance_change): one balance per account in every
//    world, record `account/<id>` part `wallet` as `{"balance": n}` (data version 1). A change is written only if the
//    record is still what was read (every world server shares it).
//  - Paying is automatic: carried gold first, the safe balance covers the rest (pay_gold; take_gold plans taking
//    carried gold from bag stacks). buy_into_bag pays and puts the bought item into the bag in one atomic write.
//  - The account's town chest record (town_chest_key, contract container format): deliver_to_town_chest puts an item
//    into it in one atomic write (a market listing that ended goes back there by itself).
//  - Shops (ShopPrice, ShopTakeRequested): a shop shows its offers as display copies in a container that is not saved
//    (is_saved); each copy has a ShopPrice. Dragging one into the bag reaches move_item, which writes a
//    ShopTakeRequested instead of moving it; the shop's module reads it in gameplay_items_set of the same tick and
//    decides the purchase.
//  - Display uids (allocate_display_uid): copies get ids from a server-local range that is never saved
//    (display_uid_base up), counted in order, so showing a shop never changes the saved uid counter of real items.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/item_world.hpp"

namespace retreat::gameplay_api {

// The record part of the account's safe balance (the wallet module's id, which made it).
inline constexpr std::string_view balance_record_part = "wallet";
// The data version of the balance record.
inline constexpr std::uint32_t balance_record_version = 1;
// The record part of the account's town chest (the town_chest module's id, which made it).
inline constexpr std::string_view town_chest_record_part = "town_chest";
// The first uid of display copies; real item uids never get near it.
inline constexpr std::uint64_t display_uid_base = std::uint64_t{1} << 62U;

// Where an account's safe balance is saved (every world of the account).
[[nodiscard]] engine_store::RecordKey balance_key(const AccountId& account);
// Where an account's town chest is saved (every world of the account).
[[nodiscard]] engine_store::RecordKey town_chest_key(const AccountId& account);

struct BalanceRead {
    std::uint64_t balance = 0;
    std::optional<engine_store::StoredRecord> record;
};
// The saved balance of `account` now and the record it came from (0 and none without records or without a record).
[[nodiscard]] std::expected<BalanceRead, GameplayError> read_balance(engine_api::World& world,
                                                                     const AccountId& account);
// The record data of a balance.
[[nodiscard]] engine_store::Json balance_record(std::uint64_t balance);
// The account's new balance, written only if its record is still `seen`.
[[nodiscard]] ExtraRecords balance_change(const AccountId& account, std::optional<engine_store::StoredRecord> seen,
                                          std::uint64_t balance);
// Shows `balance` on the wallet of every playing character of `account` here (after a change was saved, so the window
// does not wait for the next read).
void show_balance(engine_api::World& world, const AccountId& account, std::uint64_t balance);

// The price of a display copy in a shop, and a note for its tooltip ("sold by Bob").
struct ShopPrice {
    std::uint64_t gold = 0;
    std::string note;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.shop_price"};
    static void net_fields(auto& self, auto&& field) {
        field("gold", self.gold);
        field("note", self.note);
    }
    [[nodiscard]] bool operator==(const ShopPrice&) const = default;
};

// "`player` dragged shop copy `copy` from `from` to `(x, y, rotated)` of `to`" (message): written by move_item (a
// command), read by the shop's module in gameplay_items_set.
struct ShopTakeRequested {
    PlayerId player;
    ItemUid copy;
    ContainerId from;
    ContainerId to;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    bool rotated = false;
    [[nodiscard]] bool operator==(const ShopTakeRequested&) const = default;
};

// What taking gold from a bag changes: stacks that shrink (new quantity) and stacks that go.
struct GoldTaken {
    std::vector<PlacedItem> shrunk;
    std::vector<ItemUid> removed;
    [[nodiscard]] bool operator==(const GoldTaken&) const = default;
};

// Plans taking `amount` carried gold (stacks of `gold_base`) from `bag`: the smallest stacks first (then the lowest
// uid), so as few cells as possible stay taken. Empty when there is not enough. Pure.
[[nodiscard]] std::optional<GoldTaken> take_gold(std::span<const PlacedItem> bag, std::string_view gold_base,
                                                 std::uint64_t amount);
// How much carried gold `bag` holds.
[[nodiscard]] std::uint64_t carried_gold(std::span<const PlacedItem> bag, std::string_view gold_base);

struct PaymentSplit {
    std::uint64_t from_carried = 0;
    std::uint64_t from_balance = 0;
    [[nodiscard]] bool operator==(const PaymentSplit&) const = default;
};
// How a price is paid (carried gold first, the safe balance covers the rest); empty when both together are not enough.
// Pure.
[[nodiscard]] std::optional<PaymentSplit> split_payment(std::uint64_t price, std::uint64_t carried,
                                                        std::uint64_t balance);

// A payment planned by pay_gold: bag stacks to change, the balance record to write.
struct Payment {
    GoldTaken taken;
    ExtraRecords records;
    // The payer's new balance, when the balance paid part of it.
    std::optional<std::uint64_t> new_balance;
};
// Plans paying `price` for `payer` from its bag's carried gold, then its account's balance (the balance record written
// only if unchanged). The error is for the player.
[[nodiscard]] std::expected<Payment, GameplayError> pay_gold(engine_api::World& world, const PlayingCharacter& payer,
                                                             std::uint64_t price, std::string_view gold_base);
// Adds `more` to `records` (one batch).
void merge_records(ExtraRecords& records, ExtraRecords more);

// Where the player dropped a bought item in the bag.
struct DropCell {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    bool rotated = false;
};
// A purchase into the buyer's bag (see buy_into_bag).
struct Purchase {
    // The bought item, with its real uid.
    GridItem item;
    // Where it was dropped (empty, or a place it does not fit: the first free place).
    std::optional<DropCell> at;
    std::uint64_t price = 0;
    // The base of carried gold.
    std::string gold_base;
    // More records written in the same batch (a market listing removed, the seller paid).
    ExtraRecords also;
};
// Pays `purchase.price` (pay_gold) and puts the item into `buyer`'s bag, in one atomic write (bag, balance and
// `purchase.also` together; nothing changes when any part fails). Returns the buyer's new balance when the balance
// paid. The error is for the player.
[[nodiscard]] std::expected<std::optional<std::uint64_t>, GameplayError> buy_into_bag(engine_api::World& world,
                                                                                      PlayerId player,
                                                                                      const PlayingCharacter& buyer,
                                                                                      Purchase purchase);

// Where an item goes into a town chest holding `items`: at the left, below the lowest item (the chest grows rows below
// its lowest item: no limit, so this always fits). Pure.
[[nodiscard]] UVec2 chest_place_below(std::span<const PlacedItem> items);
// Puts `item` (its own uid) into `account`'s town chest, plus `also`, in one atomic write. The item may be in an open
// container here (it leaves it: a trade offer that does not fit back into the bag) or nowhere in the world (a market
// listing that ended). When the chest is open here the item goes into that container; otherwise its record is written
// (only if unchanged), and an open chest in another world reads it again on its own. Either way it lands below the
// chest's lowest item. Fails, changing nothing, when another server wrote the chest or `also`'s records at the same
// moment.
[[nodiscard]] std::expected<void, GameplayError> deliver_to_town_chest(engine_api::World& world, PlayerId player,
                                                                       const AccountId& account, GridItem item,
                                                                       ExtraRecords also);

// The next display uid. Server-local and never saved.
[[nodiscard]] ItemUid allocate_display_uid(engine_api::World& world);

}  // namespace retreat::gameplay_api
