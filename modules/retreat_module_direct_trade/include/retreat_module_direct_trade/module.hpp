// Direct trade (crawler plan, phase 5; port of the Rust `retreat_module_direct_trade`): two players hand each other
// items. Decided with the user: only in the city; items and carried gold can be offered; both confirm; atomic swap.
//
// - Asking (`trade.request <name>`, the "Trade with (name)" field of the "Trade" panel, key T): both must stand in a
//   safe area and near each other, within DirectTradeConfig::reach (decided with the user 2026-11-28). The asked
//   player's panel opens by itself: `trade.accept` / `trade.decline` (accepting checks the distance again). A request
//   lasts DirectTradeConfig::request_seconds.
// - Offering: each side has its offer container `trade_offer/<character>` (the contract's kind TradeOffer: saved in
//   record part trade_record_part of the character and carried, so a death drops it like the bag). Dragging a bag item
//   onto "Your offer" (`trade.put <uid> <x> <y> <0|1>`) and back into the bag are ordinary atomic item moves; carried
//   gold is offered as its gold stacks. The other side sees a display copy of the offer (`trade_view/<character>`, kind
//   TradeView, not saved), titled with the partner's name, its footer saying whether the partner confirmed.
// - Confirming (`trade.confirm`): any change of either offer takes both confirmations back, and a client's
//   confirmation carries the signature of the partner's offer as it showed it (offer_signature), so it never counts for
//   an offer that changed on the way. When both confirmed, everything changes hands in one atomic write of both offers
//   and both bags (each item keeps its uid, placed at the first free place of the other's bag); if it does not fit,
//   nothing moves, both confirmations are taken back and both are told.
// - Ending: `trade.cancel`, leaving the city, walking out of reach, or stopping playing ends the trade; whatever stays
//   in an offer outside a trade goes back to the bag, and what does not fit there goes to the account's town chest
//   (deliver_to_town_chest; session choice: an offer is never extra room to carry).
// - What a player sees: TradeState on `trade_state_<character>` (private) and one HUD line at the bottom right
//   (trade_line).
// - Sound (crawler phase 6): DirectTradeConfig::done_sound (default empty: silent), heard by each of the two players
//   when the swap happened, from the synced, private TradeState::trades_done (sounds.cpp).
//
// Refusals are the player's TradeState::notice, never errors (except without a playing character). Assertions (this
// machine's player): `assert.trade_partner <name|nobody>`, `assert.trade_offered <count>` (items in the partner's offer
// as seen here), `assert.trade_notice <text...>`.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_direct_trade/book.hpp"

namespace retreat::modules_direct_trade {

// This module's record part (the offer container).
inline constexpr std::string_view trade_record_part = "direct_trade";
// The panel of trading.
inline constexpr std::string_view panel_id = "direct_trade";
// The HUD line of trading (bottom right).
inline constexpr std::string_view trade_widget = "trade_line";

// Placeholder numbers (the game inserts its own before installing the module).
struct DirectTradeConfig {
    // The offer grid.
    std::uint32_t columns = 6;
    std::uint32_t rows = 4;
    // How long a request waits for an answer.
    float request_seconds = 30.0F;
    // How near the two players must stand (metres, horizontal).
    float reach = 5.0F;
    // How long a notice stays in the HUD line.
    float notice_seconds = 5.0F;
    // The swap happened, heard by each of the two players (empty: silent).
    std::optional<gameplay_api::SoundCue> done_sound;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

// What a player sees of trading (on `trade_state_<character>`; shared, private to the player).
struct TradeState {
    gameplay_api::CharacterId character;
    // Who asks this character to trade (empty: nobody).
    std::string requested_by;
    // The trade partner (empty: not trading).
    std::string partner;
    bool you_confirmed = false;
    bool they_confirmed = false;
    // The last refusal or problem (empty: none).
    std::string notice;
    // Grows with every notice, so the same text twice is shown twice.
    std::uint32_t notice_serial = 0;
    // Trades this character finished in this session (its sound's id).
    std::uint32_t trades_done = 0;

    // Version 2: `trades_done` (crawler phase 6).
    static constexpr engine_api::NetStateInfo net{.id = "direct_trade.state", .version = 2};
    static void net_fields(auto& self, auto&& field) {
        field("character", self.character);
        field("requested_by", self.requested_by);
        field("partner", self.partner);
        field("you_confirmed", self.you_confirmed);
        field("they_confirmed", self.they_confirmed);
        field("notice", self.notice);
        field("notice_serial", self.notice_serial);
        field("trades_done", self.trades_done);
    }
    [[nodiscard]] bool operator==(const TradeState&) const = default;
};

// The entity name of a character's trade state.
[[nodiscard]] std::string trade_state_name(const gameplay_api::CharacterId& character);

// (base, quantity, x, y) of an offered item: the facts both machines see of an offer.
using OfferLine = std::tuple<std::string, std::uint32_t, std::uint32_t, std::uint32_t>;
// A signature of an offer's items (FNV-1a over them, sorted, so the order of reading does not matter). Pure.
[[nodiscard]] std::uint64_t offer_signature(std::span<const OfferLine> lines);
// The trade's HUD line for `state` (empty: nothing to show). Pure.
[[nodiscard]] std::string trade_line(const TradeState& state);

// Adds direct trade and the `trade.*` commands (the manifest's `plugin`).
void install_direct_trade(engine_api::App& app);

}  // namespace retreat::modules_direct_trade
