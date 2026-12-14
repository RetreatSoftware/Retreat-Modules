// Replaces the Rust tests of crates/retreat_gameplay_api/src/economy.rs.
#include "retreat_gameplay_api/economy.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

PlacedItem stack(std::uint64_t uid, std::uint32_t quantity) {
    return PlacedItem{.item = GridItem{.uid = ItemUid{.value = uid},
                                       .base = "gold",
                                       .rarity = "common",
                                       .affixes = {},
                                       .level_requirement = 0,
                                       .quantity = quantity,
                                       .size = UVec2{1, 1}},
                      .place = ItemPlace{.container = ContainerId{.value = "bag/ada-1"},
                                         .x = static_cast<std::uint32_t>(uid),
                                         .y = 0,
                                         .rotated = false}};
}

TEST(Economy, GoldComesFromTheSmallestStacksFirst) {
    const std::vector<PlacedItem> bag = {stack(1, 1000), stack(2, 30), stack(3, 50)};
    const auto taken = take_gold(bag, "gold", 60);
    ASSERT_TRUE(taken.has_value());
    const auto taken_value = taken.value_or(GoldTaken{});
    EXPECT_EQ(taken_value.removed, std::vector<ItemUid>{ItemUid{.value = 2}});
    ASSERT_EQ(taken_value.shrunk.size(), 1U);
    EXPECT_EQ(taken_value.shrunk[0].item.uid, ItemUid{.value = 3});
    EXPECT_EQ(taken_value.shrunk[0].item.quantity, 20U);
    EXPECT_EQ(carried_gold(bag, "gold"), 1080U);
}

TEST(Economy, TakingMoreGoldThanCarriedIsRefused) {
    const std::vector<PlacedItem> bag = {stack(1, 10)};
    EXPECT_FALSE(take_gold(bag, "gold", 11).has_value());
    const auto all = take_gold(bag, "gold", 10);
    ASSERT_TRUE(all.has_value());
    const auto all_value = all.value_or(GoldTaken{});
    EXPECT_EQ(all_value.removed, std::vector<ItemUid>{ItemUid{.value = 1}});
    EXPECT_TRUE(all_value.shrunk.empty());
}

TEST(Economy, CarriedGoldPaysFirstAndTheBalanceCoversTheRest) {
    EXPECT_EQ(split_payment(30, 50, 0), (PaymentSplit{.from_carried = 30, .from_balance = 0}));
    EXPECT_EQ(split_payment(30, 10, 25), (PaymentSplit{.from_carried = 10, .from_balance = 20}));
    EXPECT_EQ(split_payment(30, 0, 30), (PaymentSplit{.from_carried = 0, .from_balance = 30}));
    EXPECT_EQ(split_payment(30, 10, 19), std::nullopt);
    EXPECT_EQ(split_payment(0, 0, 0), (PaymentSplit{.from_carried = 0, .from_balance = 0}));
}

TEST(Economy, TheBalanceRecordKeepsTheWalletFormat) {
    const AccountId ada{.value = "ada"};
    EXPECT_EQ(balance_key(ada).part, "wallet");
    engine_store::Json expected = engine_store::Json::object();
    expected["balance"] = 42;
    EXPECT_TRUE(engine_store::json_equal(balance_record(42), expected));
    EXPECT_EQ(town_chest_key(ada).part, "town_chest");
}

TEST(Economy, ADeliveredItemGoesBelowTheLowestInTheChest) {
    EXPECT_EQ(chest_place_below({}), (UVec2{0, 0}));
    PlacedItem tall = stack(5, 1);
    tall.item.size = UVec2{1, 3};
    tall.place.y = 2;
    const std::vector<PlacedItem> items = {stack(1, 1), tall};
    EXPECT_EQ(chest_place_below(items), (UVec2{0, 5}));
}

TEST(Economy, DisplayUidsCountUpFromTheirOwnRange) {
    engine_api::World world;
    EXPECT_EQ(allocate_display_uid(world), ItemUid{.value = display_uid_base});
    EXPECT_EQ(allocate_display_uid(world), ItemUid{.value = display_uid_base + 1});
}

}  // namespace
}  // namespace retreat::gameplay_api
