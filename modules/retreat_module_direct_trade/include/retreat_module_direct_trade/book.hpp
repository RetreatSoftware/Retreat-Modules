// Trade requests and open trades as plain data, with the trade rules as pure methods (port of `book.rs`). Only the
// machine that decides the game keeps a TradeBook.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "retreat_gameplay_api/account.hpp"

namespace retreat::modules_direct_trade {

// A trade request not yet answered.
struct TradeRequest {
    gameplay_api::CharacterId from;
    gameplay_api::CharacterId to;
    std::uint32_t ticks_left = 0;
    [[nodiscard]] bool operator==(const TradeRequest&) const = default;
};

// What a side of a trade offers, as last seen: (item uid, quantity) of each offered item.
using OfferSeen = std::vector<std::pair<std::uint64_t, std::uint32_t>>;

// An open trade between `a` (who asked) and `b`.
struct Trade {
    gameplay_api::CharacterId a;
    gameplay_api::CharacterId b;
    bool a_confirmed = false;
    bool b_confirmed = false;
    OfferSeen a_offer;
    OfferSeen b_offer;

    // The other side of `character` (empty: not in this trade).
    [[nodiscard]] std::optional<gameplay_api::CharacterId> partner_of(const gameplay_api::CharacterId& character) const;
    // Whether `character` confirmed.
    [[nodiscard]] bool confirmed(const gameplay_api::CharacterId& character) const;
    [[nodiscard]] bool both_confirmed() const {
        return a_confirmed && b_confirmed;
    }
    [[nodiscard]] bool operator==(const Trade&) const = default;
};

// Every request and open trade (a server-only resource, not simulation state).
struct TradeBook {
    // The text is for the player.
    using Result = std::expected<void, std::string>;

    std::vector<TradeRequest> requests;
    std::vector<Trade> trades;

    // The trade `character` is in (nullptr: none).
    [[nodiscard]] const Trade* trade_of(const gameplay_api::CharacterId& character) const;
    [[nodiscard]] Trade* trade_of(const gameplay_api::CharacterId& character);
    // The request waiting for `character`'s answer (nullptr: none).
    [[nodiscard]] const TradeRequest* request_for(const gameplay_api::CharacterId& character) const;
    // `from` asks `to` to trade (a newer request to `to` replaces an older one).
    [[nodiscard]] Result request(const gameplay_api::CharacterId& from, const gameplay_api::CharacterId& to,
                                 std::uint32_t ticks);
    // `character` accepts its request: the trade opens.
    [[nodiscard]] Result accept(const gameplay_api::CharacterId& character);
    // `character` declines its request.
    [[nodiscard]] Result decline(const gameplay_api::CharacterId& character);
    // `character` ends its trade; returns the partner.
    [[nodiscard]] std::expected<gameplay_api::CharacterId, std::string> cancel(
        const gameplay_api::CharacterId& character);
    // `character` confirms the offers as they are.
    [[nodiscard]] Result confirm(const gameplay_api::CharacterId& character);
    // The offers of `character`'s trade are now `mine` and `theirs`: any change takes both confirmations back.
    void see_offers(const gameplay_api::CharacterId& character, OfferSeen mine, OfferSeen theirs);
    // Takes both confirmations of `character`'s trade back (a swap that did not fit).
    void unconfirm(const gameplay_api::CharacterId& character);
    // One tick: requests count down and expire.
    void tick();
    // Trades and requests of characters not in `allowed` end. Returns the characters whose trade ended.
    std::vector<gameplay_api::CharacterId> keep_only(std::span<const gameplay_api::CharacterId> allowed);
};

}  // namespace retreat::modules_direct_trade
