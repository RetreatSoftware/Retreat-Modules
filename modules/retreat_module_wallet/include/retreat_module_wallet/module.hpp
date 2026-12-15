// Wallet (crawler plan, phase 2): every character's safe balance. Currency is both (decided with the user): gold
// found in dungeons is a carried item (a stack in the bag, lost on death) until it is deposited into the safe balance
// in the city; the balance is never lost.
//
// One balance per account, in every world (decided with the user 2026-11-28; carried gold stays in each character's
// bag). It is saved in this module's record part `wallet` of `account/<id>` (no world in the key). Every world server
// shares the records, so two characters of one account in two worlds may deposit at the same moment: a deposit or
// withdrawal reads the balance fresh and writes bag and balance only if the balance record is still what it read
// (`ExtraRecords::expect_unchanged`); if another world wrote it in between, nothing moves and the player is told to try
// again. The contract's `Wallet` on the entity `wallet_<character>`, made on the authoritative machine while the
// character plays (private to its player), shows the account's balance and is read again every
// `WalletConfig::refresh_seconds`.
//
// Commands (player requests, routed to the server; only in a safe area within reach of a deposit spot, the map's
// `ServiceSpots` of kind `deposit`): `wallet.deposit` moves all carried gold from the bag into the balance;
// `wallet.withdraw <amount>` takes gold out of the balance into the bag (onto gold stacks, then new stacks; refused
// when it does not fit). Each is one atomic save of the bag and the balance (the contract's item transaction), so gold
// is never doubled or lost. A "Gold deposit" panel (Deposit all, an amount field to withdraw) shows at a deposit spot.
// Assertion: `assert.wallet_balance <amount>`.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"

namespace retreat::modules_wallet {

// This module's record part (and id): the contract's balance record part.
inline constexpr std::string_view wallet_record_part = "wallet";
// The `ServiceSpots` kind of a deposit spot.
inline constexpr std::string_view deposit_spot_kind = "deposit";
// The panel shown at a deposit spot.
inline constexpr const char* panel_id = "wallet";

// Which base is gold, and how often a shown balance is read again (placeholder; insert before installing to change).
struct WalletConfig {
    std::string gold_base = "gold";
    // How often each playing character's shown balance is read again, so it shows what the account's characters in
    // other worlds deposited or withdrew.
    float refresh_seconds = 0.5F;
};

// Where an account's balance is saved (every world of the account): the contract's `balance_key`.
[[nodiscard]] engine_store::RecordKey wallet_key(const gameplay_api::AccountId& account);

// Adds wallets and the `wallet.*` commands.
void install_wallet(engine_api::App& app);

}  // namespace retreat::modules_wallet
