// Replaces the Rust tests of crates/retreat_module_item_rolls/tests/item_rolls/main.rs: grants land in the bag with
// new unique uids that survive a restart, a full bag gets nothing, the same seed rolls the same items, and test
// commands reach the server only when allowed.
#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "harness.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/ui_panel.hpp"

namespace retreat::modules_item_rolls::testing {
namespace {

TEST(ItemRolls, AChosenItemRollsItsRarityAffixesAndRequirement) {
    Game game;
    game.ok("items.grant sword rare 4");
    const auto items = game.bag();
    ASSERT_EQ(items.size(), 1U);
    const gameplay_api::GridItem& sword = items[0].item;
    EXPECT_EQ(sword.rarity, "rare");
    EXPECT_EQ(sword.level_requirement, 4U);
    ASSERT_EQ(sword.affixes.size(), 2U);
    for (const auto& affix : sword.affixes) {
        EXPECT_TRUE(affix.value >= 4 && affix.value <= 8) << affix.value;
    }
    const std::string unknown = game.error_of("items.grant axe rare 1");
    EXPECT_NE(unknown.find("unknown item base `axe`"), std::string::npos) << unknown;
    EXPECT_NE(unknown.find("sword"), std::string::npos) << unknown;
}

TEST(ItemRolls, TheSameSeedRollsTheSameItems) {
    const auto roll = [](std::uint64_t seed) {
        Game game(ItemRollsConfig{}, seed);
        game.ok("items.grant_test 3");
        std::vector<gameplay_api::GridItem> items;
        for (const auto& placed : game.bag()) {
            items.push_back(placed.item);
        }
        return items;
    };
    const auto first = roll(7);
    EXPECT_EQ(first.size(), 3U);
    EXPECT_EQ(first, roll(7));
    for (const auto& item : first) {
        EXPECT_EQ(item.base, "sword");
        EXPECT_TRUE(item.level_requirement >= 1 && item.level_requirement <= 10) << item.level_requirement;
    }
}

TEST(ItemRolls, AFullBagGetsNothingAndSaysSo) {
    Game game;
    game.ok("items.grant_test 4");
    EXPECT_EQ(game.bag().size(), 4U);
    EXPECT_NE(game.refusal("items.grant_test 1").find("full"), std::string::npos);
    EXPECT_EQ(game.bag().size(), 4U);
}

TEST(ItemRolls, UidsStayUniqueAcrossARestart) {
    Game first;
    first.ok("items.grant_gold 150");
    std::vector<std::uint64_t> before;
    for (const auto& placed : first.bag()) {
        before.push_back(placed.item.uid.value);
    }
    // A restart: the same records, a new process.
    Game second(ItemRollsConfig{}, 1, std::move(first.app.world().resource<engine_store::RecordStore>()));
    second.ok("items.grant sword common 1");
    std::uint64_t after = 0;
    for (const auto& placed : second.bag()) {
        if (placed.item.base == "sword") {
            after = placed.item.uid.value;
        }
    }
    ASSERT_NE(after, 0U) << "the sword was granted";
    EXPECT_EQ(std::ranges::count(before, after), 0) << after << " was handed out before";
    EXPECT_GT(after, *std::ranges::max_element(before));
}

TEST(ItemRolls, ClientsMayDoTestCommandsOnlyWhenTestsAreOn) {
    const auto allowed = [](bool test_commands) {
        Game game(ItemRollsConfig{.test_commands = test_commands});
        return game.app.world().resource<engine_api::NetAllowedCommands>().ids.contains("items.grant_test");
    };
    EXPECT_FALSE(allowed(false));
    EXPECT_TRUE(allowed(true));
}

// New in C++ (no Rust test): the commands' own checks and the test panel.
TEST(ItemRolls, GoldGoesIntoStacksAndBadCountsAreErrors) {
    Game game;
    game.ok("items.grant_gold 150");
    game.ok("items.grant_gold 60");
    std::uint32_t total = 0;
    for (const auto& placed : game.bag()) {
        EXPECT_EQ(placed.item.base, "gold");
        total += placed.item.quantity;
    }
    EXPECT_EQ(total, 210U);
    EXPECT_EQ(game.bag().size(), 3U) << "100 + 100 + 10";
    EXPECT_NE(game.error_of("items.grant_gold 0").find("amount must be at least 1"), std::string::npos);
    EXPECT_NE(game.error_of("items.grant_test 21").find("count must be 1 to 20"), std::string::npos);
    EXPECT_NE(game.error_of("items.grant sword epic 1").find("unknown rarity `epic`"), std::string::npos);
}

TEST(ItemRolls, TheTestPanelShowsOnlyWhileAPlayerPlaysWithTestsOn) {
    Game game(ItemRollsConfig{.test_commands = true});
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_TRUE(game.app.world().resource<engine_api::UiPanels>().is_visible(test_panel_id));
    Game quiet;
    quiet.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(quiet.app.world().resource<engine_api::UiPanels>().is_visible(test_panel_id));
}

}  // namespace
}  // namespace retreat::modules_item_rolls::testing
