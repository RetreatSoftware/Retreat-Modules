// Ports of the Rust tests of retreat_module_npc_vendor (crates/retreat_module_npc_vendor/tests/npc_vendor/main.rs):
//   prices_come_from_the_item_value
//   the_shop_shows_priced_copies_that_are_never_saved
//   buying_with_carried_gold_pays_and_places_in_one_saved_write
//   carried_gold_pays_first_and_the_balance_covers_the_rest
//   too_little_gold_or_room_refuses_and_changes_nothing
//   selling_puts_the_price_into_the_saved_balance
//   the_shop_is_only_at_the_vendor_and_closes_when_walking_away
//   a_purchase_is_heard_once_by_the_buyer
//   a_purchase_is_silent_by_default
//   a_too_loud_purchase_names_its_field
// plus the C++-only cases at the end.
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"

namespace retreat::modules_npc_vendor::testing {
namespace {

using Items = std::vector<std::pair<std::string, std::uint32_t>>;

gameplay_api::GridItem item_of(const char* base, const char* rarity, std::size_t affixes, std::uint32_t quantity) {
    gameplay_api::GridItem item{.uid = {.value = 1},
                                .base = base,
                                .rarity = rarity,
                                .affixes = {},
                                .level_requirement = 1,
                                .quantity = quantity,
                                .size = gameplay_api::UVec2{1, 1}};
    for (std::size_t i = 0; i < affixes; ++i) {
        item.affixes.push_back(gameplay_api::RolledAffix{.affix = "strength", .value = 1});
    }
    return item;
}

TEST(NpcVendor, PricesComeFromTheItemValue) {
    const NpcVendorConfig vendor = config();
    using Value = std::optional<std::uint64_t>;
    EXPECT_EQ(item_value(vendor, item_of("short_sword", "common", 0, 1)), Value{40});
    EXPECT_EQ(item_value(vendor, item_of("short_sword", "rare", 1, 1)), Value{132});
    EXPECT_EQ(item_value(vendor, item_of("cap", "common", 0, 2)), Value{40});
    EXPECT_EQ(item_value(vendor, item_of("gold", "common", 0, 50)), Value{});
    EXPECT_EQ(item_value(vendor, item_of("boots", "common", 0, 1)), Value{});
    EXPECT_EQ(buy_price(vendor, item_of("short_sword", "common", 0, 1)), Value{40});
    EXPECT_EQ(sell_price(vendor, item_of("short_sword", "common", 0, 1)), Value{20});
}

TEST(NpcVendor, TheShopShowsPricedCopiesThatAreNeverSaved) {
    Game game;
    const auto body = game.start(0.0F, 0);
    game.send("vendor.open");
    EXPECT_EQ(game.notice(body), "");
    const ItemUid copy = game.first_copy();
    EXPECT_GE(copy.value, gameplay_api::display_uid_base) << "a display uid";
    game.app.world().resource<gameplay_api::SoloPlayer>().player = std::nullopt;
    EXPECT_NE(game.error_of("assert.vendor_price short_sword 40"), "") << "the assertion is this machine's player's";
    game.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    EXPECT_EQ(game.error_of("assert.vendor_open"), "");
    EXPECT_EQ(game.error_of("assert.vendor_price short_sword 40"), "");
    EXPECT_NE(game.error_of("assert.vendor_price short_sword 41"), "");
    EXPECT_NE(game.error_of("assert.vendor_closed"), "");
    const auto record = game.app.world().resource<engine_store::RecordStore>().read(
        RecordKey{.owner = "character/ada-1", .part = "npc_vendor"});
    ASSERT_TRUE(record.has_value());
    EXPECT_FALSE(record->has_value());
}

TEST(NpcVendor, BuyingWithCarriedGoldPaysAndPlacesInOneSavedWrite) {
    Game game;
    const auto body = game.start(0.0F, 100);
    game.send("vendor.open");
    const ItemUid copy = game.first_copy();
    game.drag_into_bag(copy, 3, 0);
    EXPECT_EQ(game.notice(body), "");
    EXPECT_EQ(game.bag_items(), (Items{{"gold", 60}, {"short_sword", 1}}));
    const auto items = gameplay_api::container_items(game.app.world(), bag_id());
    const auto sword =
        std::ranges::find_if(items, [](const auto& placed) { return placed.item.base == "short_sword"; });
    ASSERT_NE(sword, items.end());
    EXPECT_EQ(sword->place.x, 3U) << "where it was dropped";
    EXPECT_EQ(sword->place.y, 0U);
    EXPECT_LT(sword->item.uid.value, gameplay_api::display_uid_base) << "a real uid";
    const auto saved = game.app.world().resource<engine_store::RecordStore>().read(
        RecordKey{.owner = "character/ada-1", .part = "bag"});
    if (!saved) {
        FAIL();
    }
    const auto& bag = *saved;
    if (!bag) {
        FAIL() << "the bag was not saved";
    }
    EXPECT_EQ(bag->data["items"].size(), 2U) << "both saved";
    EXPECT_EQ(game.first_copy(), copy) << "the copy is still offered (unlimited stock)";
}

TEST(NpcVendor, CarriedGoldPaysFirstAndTheBalanceCoversTheRest) {
    Game game;
    const auto body = game.start(0.0F, 15);
    game.set_balance(50);
    game.send("vendor.open");
    const ItemUid copy = game.first_copy();
    // 40: the 15 carried, then 25 from the balance, in one write.
    game.drag_into_bag(copy, 1, 0);
    EXPECT_EQ(game.notice(body), "");
    EXPECT_EQ(game.saved_balance(), std::optional<std::uint64_t>{25});
    EXPECT_EQ(game.bag_items(), (Items{{"short_sword", 1}}));
    // From the balance alone: not enough.
    game.drag_into_bag(copy, 2, 0);
    EXPECT_EQ(game.notice(body), "that costs 40 gold; you have 0 carried and 25 safe");
    EXPECT_EQ(game.saved_balance(), std::optional<std::uint64_t>{25}) << "nothing changed";
    game.set_balance(45);
    game.drag_into_bag(copy, 2, 0);
    EXPECT_EQ(game.notice(body), "");
    EXPECT_EQ(game.saved_balance(), std::optional<std::uint64_t>{5});
}

TEST(NpcVendor, TooLittleGoldOrRoomRefusesAndChangesNothing) {
    Game game;
    const auto body = game.start(0.0F, 30);
    game.send("vendor.open");
    const ItemUid copy = game.first_copy();
    game.drag_into_bag(copy, 0, 0);
    EXPECT_EQ(game.notice(body), "that costs 40 gold; you have 30 carried and 0 safe");
    EXPECT_EQ(game.bag_items(), (Items{{"gold", 30}}));
    // A drop on anything but the bag (here: a container that is not even open) buys nothing.
    const auto equipment = gameplay_api::container_id(ContainerKind::Equipment, ada().id);
    [[maybe_unused]] const auto moved =
        (gameplay_api::move_item(game.app.world(), PlayerId{.value = 0}, copy, equipment, 0, 0, false));
    game.tick();
    EXPECT_EQ(game.bag_items(), (Items{{"gold", 30}}));
}

TEST(NpcVendor, SellingPutsThePriceIntoTheSavedBalance) {
    Game game;
    const auto body = game.start(0.0F, 100);
    game.add_unique("cap", 2, 2);
    ItemUid cap;
    ItemUid gold;
    for (const auto& placed : gameplay_api::container_items(game.app.world(), bag_id())) {
        (placed.item.base == "cap" ? cap : gold) = placed.item.uid;
    }
    game.send("vendor.open");
    game.send("vendor.sell " + std::to_string(cap.value) + " 0 0 0");
    EXPECT_EQ(game.notice(body), "");
    EXPECT_EQ(game.saved_balance(), std::optional<std::uint64_t>{10});
    EXPECT_EQ(game.bag_items(), (Items{{"gold", 100}}));
    game.send("vendor.sell " + std::to_string(gold.value) + " 0 0 0");
    EXPECT_EQ(game.notice(body), "the vendor does not buy that");
    EXPECT_EQ(game.saved_balance(), std::optional<std::uint64_t>{10});
}

TEST(NpcVendor, TheShopIsOnlyAtTheVendorAndClosesWhenWalkingAway) {
    Game game;
    const auto body = game.start(10.0F, 0);
    game.send("vendor.open");
    EXPECT_EQ(game.notice(body), "walk up to the vendor in the city");
    game.app.world().get<engine_api::Transform>(body).translation.x = 0.5F;
    game.send("vendor.open");
    EXPECT_TRUE(gameplay_api::container_entity(game.app.world(), shop_id()).has_value());
    game.app.world().get<engine_api::Transform>(body).translation.x = 9.0F;
    game.tick();
    EXPECT_FALSE(gameplay_api::container_entity(game.app.world(), shop_id()).has_value()) << "closed";
    EXPECT_TRUE(gameplay_api::container_items(game.app.world(), shop_id()).empty()) << "its copies went too";
}

// Crawler phase 6: a purchase is heard once by its buyer; a refused one is silent.
TEST(NpcVendor, APurchaseIsHeardOnceByTheBuyer) {
    NpcVendorConfig vendor = config();
    vendor.purchase_sound = gameplay_api::SoundCue{.path = "sounds/purchase.wav", .volume = 0.5F};
    Game game(vendor);
    game.start(0.0F, 50);
    game.send("vendor.open");
    game.tick();
    const ItemUid copy = game.first_copy();
    game.drag_into_bag(copy, 3, 0);
    game.tick();
    const auto items = gameplay_api::container_items(game.app.world(), bag_id());
    const auto sword =
        std::ranges::find_if(items, [](const auto& placed) { return placed.item.base == "short_sword"; });
    ASSERT_NE(sword, items.end());
    EXPECT_EQ(game.heard(), std::vector<std::string>{"purchase/" + std::to_string(sword->item.uid.value)});
    for (int i = 0; i < 10; ++i) {
        game.tick();
    }
    EXPECT_TRUE(game.heard().empty()) << "a purchase is heard once";
    // 10 gold left: the next sword is refused, silently.
    game.drag_into_bag(game.first_copy(), 3, 1);
    game.tick();
    EXPECT_TRUE(game.heard().empty());
}

TEST(NpcVendor, APurchaseIsSilentByDefault) {
    Game game;
    game.start(0.0F, 100);
    game.send("vendor.open");
    game.tick();
    game.drag_into_bag(game.first_copy(), 3, 0);
    game.tick();
    EXPECT_EQ(game.bag_items().size(), 2U);
    EXPECT_TRUE(game.heard().empty());
}

TEST(NpcVendor, ATooLoudPurchaseNamesItsField) {
    NpcVendorConfig vendor = config();
    vendor.purchase_sound = gameplay_api::SoundCue{.path = "sounds/purchase.wav", .volume = 99.0F};
    try {
        const Game game(vendor);
        FAIL() << "the install should have failed";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid NpcVendorConfig: purchase_sound"), std::string::npos)
            << error.what();
    }
}

// C++-only: a vendor with no stock opens an empty shop, and an unknown base in the stock is left out.
TEST(NpcVendor, AnUnknownStockBaseIsLeftOutOfTheShop) {
    NpcVendorConfig vendor = config();
    vendor.stock.push_back(StockItem{.base = "no_such_base", .rarity = "common", .level = 1});
    Game game(vendor);
    game.start(0.0F, 0);
    game.send("vendor.open");
    EXPECT_EQ(gameplay_api::container_items(game.app.world(), shop_id()).size(), 1U);
}

// C++-only: closing and reopening gives the same offers, and a second open changes nothing.
TEST(NpcVendor, ReopeningTheShopShowsTheSameOffers) {
    Game game;
    game.start(0.0F, 0);
    game.send("vendor.open");
    game.send("vendor.open");
    EXPECT_EQ(gameplay_api::container_items(game.app.world(), shop_id()).size(), 1U);
    game.send("vendor.close");
    EXPECT_EQ(game.error_of("assert.vendor_closed"), "");
    game.send("vendor.open");
    EXPECT_EQ(game.error_of("assert.vendor_price short_sword 40"), "");
}

}  // namespace
}  // namespace retreat::modules_npc_vendor::testing
