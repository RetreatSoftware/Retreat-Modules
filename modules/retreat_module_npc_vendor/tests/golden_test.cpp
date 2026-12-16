// The prices and payments against the frozen Rust ones: `migration/reference/economy.json` holds `vendor_config` and
// `vendor_prices` (value, buy and sell price of 300 items), and the contract's `split_payment` (every price, carried
// gold and balance of a grid) and `take_gold` (200 bags) that every purchase uses. Native only: it reads the
// repository's files.
#include <gtest/gtest.h>

#include <fstream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_module_npc_vendor/module.hpp"

namespace retreat::modules_npc_vendor {
namespace {

using Json = nlohmann::json;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/economy.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

std::vector<std::pair<std::string, std::uint64_t>> pairs_of(const Json& list) {
    std::vector<std::pair<std::string, std::uint64_t>> out;
    for (const Json& entry : list) {
        out.emplace_back(entry[0].get<std::string>(), entry[1].get<std::uint64_t>());
    }
    return out;
}

gameplay_api::GridItem item_from(const Json& row) {
    gameplay_api::GridItem item;
    item.uid = {.value = row.at("uid").get<std::uint64_t>()};
    item.base = row.at("base").get<std::string>();
    item.rarity = row.at("rarity").get<std::string>();
    for (const Json& affix : row.at("affixes")) {
        item.affixes.push_back(
            gameplay_api::RolledAffix{.affix = affix[0].get<std::string>(), .value = affix[1].get<std::int32_t>()});
    }
    item.level_requirement = row.at("level").get<std::uint32_t>();
    item.quantity = row.at("quantity").get<std::uint32_t>();
    item.size = gameplay_api::UVec2{row.at("size")[0].get<std::uint32_t>(), row.at("size")[1].get<std::uint32_t>()};
    return item;
}

Json optional_json(const std::optional<std::uint64_t>& value) {
    return value ? Json(*value) : Json(nullptr);
}

TEST(NpcVendorGolden, EveryVendorPriceOfTheRustFileIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/economy.json cannot be read";
    const Json& setup = reference.at("vendor_config");
    NpcVendorConfig config;
    config.base_values = pairs_of(setup.at("base_values"));
    config.rarity_percent = pairs_of(setup.at("rarity_percent"));
    config.affix_percent = setup.at("affix_percent").get<std::uint64_t>();
    config.buy_percent = setup.at("buy_percent").get<std::uint64_t>();
    config.sell_percent = setup.at("sell_percent").get<std::uint64_t>();
    config.gold_base = setup.at("gold_base").get<std::string>();
    // The recorded percents and gold are the module's defaults (the values and rarities are the generator's data).
    const NpcVendorConfig defaults;
    EXPECT_EQ(defaults.affix_percent, config.affix_percent);
    EXPECT_EQ(defaults.buy_percent, config.buy_percent);
    EXPECT_EQ(defaults.sell_percent, config.sell_percent);
    EXPECT_EQ(defaults.gold_base, config.gold_base);
    const Json& prices = reference.at("vendor_prices");
    ASSERT_EQ(prices.size(), 300U);
    for (std::size_t index = 0; index < prices.size(); ++index) {
        const gameplay_api::GridItem item = item_from(prices[index].at("item"));
        EXPECT_EQ(optional_json(item_value(config, item)), prices[index].at("value")) << "case " << index;
        EXPECT_EQ(optional_json(buy_price(config, item)), prices[index].at("buy")) << "case " << index;
        EXPECT_EQ(optional_json(sell_price(config, item)), prices[index].at("sell")) << "case " << index;
    }
}

TEST(NpcVendorGolden, EveryPaymentSplitOfTheRustFileIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& payments = reference.at("split_payment");
    ASSERT_EQ(payments.size(), 210U);
    for (const Json& row : payments) {
        const auto split = gameplay_api::split_payment(row[0].get<std::uint64_t>(), row[1].get<std::uint64_t>(),
                                                       row[2].get<std::uint64_t>());
        if (row[3].is_null()) {
            EXPECT_FALSE(split.has_value()) << row.dump();
        } else {
            if (!split) {
                FAIL() << row.dump();
            }
            EXPECT_EQ(split->from_carried, row[3][0].get<std::uint64_t>()) << row.dump();
            EXPECT_EQ(split->from_balance, row[3][1].get<std::uint64_t>()) << row.dump();
        }
    }
}

TEST(NpcVendorGolden, EveryGoldTakingOfTheRustFileIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& takes = reference.at("take_gold");
    ASSERT_EQ(takes.size(), 200U);
    for (const Json& row : takes) {
        std::vector<gameplay_api::PlacedItem> bag;
        for (const Json& placed : row.at("bag")) {
            bag.push_back(gameplay_api::PlacedItem{
                .item =
                    gameplay_api::GridItem{.uid = {.value = placed[0].get<std::uint64_t>()},
                                           .base = placed[1].get<std::string>(),
                                           .rarity = "common",
                                           .affixes = {},
                                           .level_requirement = 1,
                                           .quantity = placed[2].get<std::uint32_t>(),
                                           .size = {placed[3].get<std::uint32_t>(), placed[4].get<std::uint32_t>()}},
                .place = gameplay_api::ItemPlace{.container = {.value = "bag/ada-1"},
                                                 .x = placed[5].get<std::uint32_t>(),
                                                 .y = placed[6].get<std::uint32_t>(),
                                                 .rotated = placed[7].get<bool>()}});
        }
        const std::uint64_t amount = row.at("amount").get<std::uint64_t>();
        EXPECT_EQ(gameplay_api::carried_gold(bag, "gold"), row.at("carried").get<std::uint64_t>()) << row.dump();
        const auto taken = gameplay_api::take_gold(bag, "gold", amount);
        const Json& expected = row.at("taken");
        if (expected.is_null()) {
            EXPECT_FALSE(taken.has_value()) << row.dump();
            continue;
        }
        if (!taken) {
            FAIL() << row.dump();
        }
        Json removed = Json::array();
        for (const gameplay_api::ItemUid uid : taken->removed) {
            removed.push_back(uid.value);
        }
        Json shrunk = Json::array();
        for (const gameplay_api::PlacedItem& placed : taken->shrunk) {
            shrunk.push_back(Json::array({placed.item.uid.value, placed.item.quantity}));
        }
        EXPECT_EQ(removed, expected.at("removed")) << row.dump();
        EXPECT_EQ(shrunk, expected.at("shrunk")) << row.dump();
    }
}

}  // namespace
}  // namespace retreat::modules_npc_vendor
