// The trade rules against the frozen Rust ones: `migration/reference/economy.json` holds `offer_signature` (81 offers)
// and `trade_book` (60 sequences of operations with the book after each). Native only: it reads the repository's files.
#include <gtest/gtest.h>

#include <cstdint>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "retreat_module_direct_trade/module.hpp"

namespace retreat::modules_direct_trade {
namespace {

using Json = nlohmann::json;
using gameplay_api::CharacterId;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/economy.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

TEST(DirectTradeGolden, EveryOfferSignatureOfTheRustFileIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/economy.json cannot be read";
    const Json& rows = reference.at("offer_signature");
    ASSERT_EQ(rows.size(), 81U);
    for (const Json& row : rows) {
        std::vector<OfferLine> lines;
        for (const Json& line : row.at("lines")) {
            lines.emplace_back(line[0].get<std::string>(), line[1].get<std::uint32_t>(), line[2].get<std::uint32_t>(),
                               line[3].get<std::uint32_t>());
        }
        EXPECT_EQ(std::to_string(offer_signature(lines)), row.at("fnv1a64").get<std::string>()) << row.dump();
    }
}

CharacterId who(const Json& value) {
    return CharacterId{.value = value.get<std::string>()};
}

OfferSeen seen(const Json& list) {
    OfferSeen out;
    for (const Json& entry : list) {
        out.emplace_back(entry[0].get<std::uint64_t>(), entry[1].get<std::uint32_t>());
    }
    return out;
}

Json result_json(const TradeBook::Result& result) {
    return result ? Json(nullptr) : Json(result.error());
}

// One operation on the book; what Rust wrote as its result.
Json apply(TradeBook& book, const Json& op) {
    const auto name = op[0].get<std::string>();
    if (name == "request") {
        return result_json(book.request(who(op[1]), who(op[2]), op[3].get<std::uint32_t>()));
    }
    if (name == "accept") {
        return result_json(book.accept(who(op[1])));
    }
    if (name == "decline") {
        return result_json(book.decline(who(op[1])));
    }
    if (name == "cancel") {
        const auto partner = book.cancel(who(op[1]));
        return partner ? Json{{"partner", partner->value}} : Json(partner.error());
    }
    if (name == "confirm") {
        return result_json(book.confirm(who(op[1])));
    }
    if (name == "see_offers") {
        book.see_offers(who(op[1]), seen(op[2]), seen(op[3]));
    } else if (name == "tick") {
        book.tick();
    } else if (name == "unconfirm") {
        book.unconfirm(who(op[1]));
    } else {
        ADD_FAILURE() << "unknown operation " << name;
    }
    return nullptr;
}

Json state_of(const TradeBook& book) {
    Json requests = Json::array();
    for (const TradeRequest& request : book.requests) {
        requests.push_back(Json::array({request.from.value, request.to.value, request.ticks_left}));
    }
    Json trades = Json::array();
    for (const Trade& trade : book.trades) {
        trades.push_back(Json::array({trade.a.value, trade.b.value, trade.a_confirmed, trade.b_confirmed}));
    }
    return Json{{"requests", requests}, {"trades", trades}};
}

TEST(DirectTradeGolden, EveryTradeBookSequenceOfTheRustFileIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& cases = reference.at("trade_book");
    ASSERT_EQ(cases.size(), 60U);
    for (const Json& sequence : cases) {
        TradeBook book;
        std::size_t step = 0;
        for (const Json& row : sequence.at("ops")) {
            const Json result = apply(book, row[0]);
            ASSERT_EQ(result, row[1]) << "case " << sequence.at("case") << " step " << step << " " << row[0].dump();
            ASSERT_EQ(state_of(book), row[2])
                << "case " << sequence.at("case") << " step " << step << " " << row[0].dump();
            ++step;
        }
    }
}

}  // namespace
}  // namespace retreat::modules_direct_trade
