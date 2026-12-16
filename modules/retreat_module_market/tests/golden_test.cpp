// The listing rules against the frozen Rust ones: `migration/reference/economy.json` holds `listing_fee` (the fee for
// every price and percent) and `listing_records` (the saved text of 20 listings and when each is offered). Native only:
// it reads the repository's files.
#include <gtest/gtest.h>

#include <cstdint>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>

#include "retreat_module_market/module.hpp"

namespace retreat::modules_market {
namespace {

using Json = nlohmann::json;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/economy.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

TEST(MarketGolden, EveryListingFeeOfTheRustFileIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/economy.json cannot be read";
    const Json& groups = reference.at("listing_fee");
    ASSERT_EQ(groups.size(), 7U);
    for (const Json& group : groups) {
        const auto percent = group.at("fee_percent").get<std::uint64_t>();
        for (const Json& row : group.at("price_fee")) {
            EXPECT_EQ(listing_fee(row[0].get<std::uint64_t>(), percent), row[1].get<std::uint64_t>())
                << percent << "% of " << row.dump();
        }
    }
}

TEST(MarketGolden, EveryListingRecordOfTheRustFileIsReadAndWrittenTheSame) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& rows = reference.at("listing_records");
    ASSERT_EQ(rows.size(), 20U);
    for (const Json& row : rows) {
        const auto text = row.at("record_text").get<std::string>();
        const auto listing = listing_from_record(engine_store::Json::parse(text));
        ASSERT_TRUE(listing.has_value()) << listing.error() << ": " << text;
        // The recorded text has sorted keys; compared as text, so 1 and 1.0 differ.
        EXPECT_EQ(Json::parse(listing_record(*listing).dump()).dump(), text);
        const auto uid = gameplay_api::ItemUid{.value = row.at("part_uid").get<std::uint64_t>()};
        EXPECT_EQ(listing->item.uid, uid);
        EXPECT_EQ(listing_part(uid), row.at("part").get<std::string>());
        ASSERT_GT(listing->expires_at, 0U);
        EXPECT_EQ(listing_offered(*listing, listing->expires_at - 1), row.at("offered_at_expiry_minus_1").get<bool>());
        EXPECT_EQ(listing_offered(*listing, listing->expires_at), row.at("offered_at_expiry").get<bool>());
    }
}

}  // namespace
}  // namespace retreat::modules_market
