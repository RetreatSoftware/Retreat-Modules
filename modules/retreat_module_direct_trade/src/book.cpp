// The trade rules (port of `book.rs`).
#include "retreat_module_direct_trade/book.hpp"

#include <algorithm>

namespace retreat::modules_direct_trade {

using gameplay_api::CharacterId;

std::optional<CharacterId> Trade::partner_of(const CharacterId& character) const {
    if (a == character) {
        return b;
    }
    if (b == character) {
        return a;
    }
    return std::nullopt;
}

bool Trade::confirmed(const CharacterId& character) const {
    if (a == character) {
        return a_confirmed;
    }
    return b == character && b_confirmed;
}

const Trade* TradeBook::trade_of(const CharacterId& character) const {
    const auto found =
        std::ranges::find_if(trades, [&](const Trade& trade) { return trade.a == character || trade.b == character; });
    return found != trades.end() ? &*found : nullptr;
}

Trade* TradeBook::trade_of(const CharacterId& character) {
    const auto found =
        std::ranges::find_if(trades, [&](const Trade& trade) { return trade.a == character || trade.b == character; });
    return found != trades.end() ? &*found : nullptr;
}

const TradeRequest* TradeBook::request_for(const CharacterId& character) const {
    const auto found =
        std::ranges::find_if(requests, [&](const TradeRequest& request) { return request.to == character; });
    return found != requests.end() ? &*found : nullptr;
}

TradeBook::Result TradeBook::request(const CharacterId& from, const CharacterId& to, std::uint32_t ticks) {
    if (from == to) {
        return std::unexpected("you cannot trade with yourself");
    }
    if (trade_of(from) != nullptr) {
        return std::unexpected("you are already trading");
    }
    if (trade_of(to) != nullptr) {
        return std::unexpected("they are already trading");
    }
    std::erase_if(requests, [&](const TradeRequest& request) { return request.to == to; });
    requests.push_back(TradeRequest{.from = from, .to = to, .ticks_left = ticks});
    return {};
}

TradeBook::Result TradeBook::accept(const CharacterId& character) {
    const TradeRequest* found = request_for(character);
    if (found == nullptr) {
        return std::unexpected("nobody asked you to trade");
    }
    const CharacterId from = found->from;
    std::erase_if(requests, [&](const TradeRequest& request) { return request.to == character; });
    if (trade_of(from) != nullptr) {
        return std::unexpected("they are already trading");
    }
    if (trade_of(character) != nullptr) {
        return std::unexpected("you are already trading");
    }
    std::erase_if(requests,
                  [&](const TradeRequest& request) { return request.from == character || request.from == from; });
    trades.push_back(Trade{.a = from, .b = character, .a_offer = {}, .b_offer = {}});
    return {};
}

TradeBook::Result TradeBook::decline(const CharacterId& character) {
    if (request_for(character) == nullptr) {
        return std::unexpected("nobody asked you to trade");
    }
    std::erase_if(requests, [&](const TradeRequest& request) { return request.to == character; });
    return {};
}

std::expected<CharacterId, std::string> TradeBook::cancel(const CharacterId& character) {
    const Trade* found = trade_of(character);
    if (found == nullptr) {
        return std::unexpected("you are not trading");
    }
    const CharacterId partner = found->a == character ? found->b : found->a;
    trades.erase(trades.begin() + (found - trades.data()));
    return partner;
}

TradeBook::Result TradeBook::confirm(const CharacterId& character) {
    Trade* trade = trade_of(character);
    if (trade == nullptr) {
        return std::unexpected("you are not trading");
    }
    (trade->a == character ? trade->a_confirmed : trade->b_confirmed) = true;
    return {};
}

void TradeBook::see_offers(const CharacterId& character, OfferSeen mine, OfferSeen theirs) {
    Trade* trade = trade_of(character);
    if (trade == nullptr) {
        return;
    }
    if (trade->a != character) {
        std::swap(mine, theirs);
    }
    if (trade->a_offer != mine || trade->b_offer != theirs) {
        trade->a_offer = std::move(mine);
        trade->b_offer = std::move(theirs);
        trade->a_confirmed = false;
        trade->b_confirmed = false;
    }
}

void TradeBook::unconfirm(const CharacterId& character) {
    if (Trade* trade = trade_of(character)) {
        trade->a_confirmed = false;
        trade->b_confirmed = false;
    }
}

void TradeBook::tick() {
    for (TradeRequest& request : requests) {
        if (request.ticks_left > 0) {
            --request.ticks_left;
        }
    }
    std::erase_if(requests, [](const TradeRequest& request) { return request.ticks_left == 0; });
}

std::vector<CharacterId> TradeBook::keep_only(std::span<const CharacterId> allowed) {
    const auto is_allowed = [&](const CharacterId& id) { return std::ranges::find(allowed, id) != allowed.end(); };
    std::vector<CharacterId> ended;
    std::erase_if(trades, [&](const Trade& trade) {
        const bool keep = is_allowed(trade.a) && is_allowed(trade.b);
        if (!keep) {
            ended.push_back(trade.a);
            ended.push_back(trade.b);
        }
        return !keep;
    });
    std::erase_if(requests,
                  [&](const TradeRequest& request) { return !is_allowed(request.from) || !is_allowed(request.to); });
    return ended;
}

}  // namespace retreat::modules_direct_trade
