// Replaces the Rust tests of crates/retreat_module_grid_inventory/tests/grid_inventory/main.rs: the bag opens with
// its saved items when a character plays and closes when it stops, moves turn and stack items, refusals reach the
// player, splits, and a network client only sends its request.
#include <gtest/gtest.h>

#include <string>

#include "harness.hpp"

namespace retreat::modules_grid_inventory::testing {
namespace {

TEST(GridInventory, TheBagOpensWithItsSavedItemsAndClosesWhenTheCharacterStops) {
    Game game;
    const engine_api::Entity body = game.spawn_body();
    game.tick();
    const auto container = gameplay_api::container_of(game.app.world(), bag_id());
    if (!container.has_value()) {
        FAIL() << "container is empty";
    }
    EXPECT_EQ(container->layout, gameplay_api::ContainerLayout::grid(4, 3, 0));
    game.give({"sword", "shield"}, 0);
    EXPECT_EQ(game.bag().size(), 2U);
    game.app.world().despawn(body);
    game.tick();
    game.despawn_removed();
    EXPECT_FALSE(gameplay_api::container_entity(game.app.world(), bag_id()).has_value());
    EXPECT_TRUE(game.bag().empty());
    game.spawn_body();
    game.tick();
    std::vector<std::string> back;
    for (const PlacedItem& placed : game.bag()) {
        back.push_back(placed.item.base);
    }
    EXPECT_EQ(back, (std::vector<std::string>{"sword", "shield"}));
}

TEST(GridInventory, AMoveTurnsAnItemAndABlockedOneTellsThePlayer) {
    Game game;
    game.spawn_body();
    game.tick();
    const auto uids = game.give({"sword", "shield"}, 0);
    // The sword stands at (0, 0); the shield at (1, 0).
    game.ok("bag.put " + std::to_string(uids[0].value) + " 1 2 1");
    const auto sword = gameplay_api::placed_item(game.app.world(), uids[0]);
    if (!sword.has_value()) {
        FAIL() << "sword is empty";
    }
    EXPECT_EQ(sword->place.x, 1U);
    EXPECT_EQ(sword->place.y, 2U);
    EXPECT_TRUE(sword->place.rotated);
    const std::string refused = game.refusal("bag.put " + std::to_string(uids[0].value) + " 2 1 0");
    EXPECT_NE(refused.find("does not fit"), std::string::npos) << refused;
    EXPECT_NE(game.notice().text.find("does not fit"), std::string::npos);
    // Saved: the record holds the turned sword.
    const auto record = game.app.world().resource<engine_store::RecordStore>().read(
        engine_store::RecordKey{.owner = "character/ada-1", .part = std::string(bag_record_part)});
    if (!record.has_value() || !record->has_value()) {
        FAIL() << "record is empty";
    }
    const auto saved = gameplay_api::items_from_record((*record)->data, bag_id());
    if (!saved.has_value()) {
        FAIL() << "saved is empty";
    }
    bool turned = false;
    for (const PlacedItem& placed : *saved) {
        turned = turned || (placed.item.uid == uids[0] && placed.place.rotated);
    }
    EXPECT_TRUE(turned);
}

TEST(GridInventory, GoldStacksMergeOnADropAndSplitOff) {
    Game game;
    game.spawn_body();
    game.tick();
    game.give({}, 150);
    const auto quantities = [&game] {
        std::vector<std::uint32_t> found;
        for (const PlacedItem& placed : game.bag()) {
            found.push_back(placed.item.quantity);
        }
        return found;
    };
    const std::vector<PlacedItem> stacks = game.bag();
    EXPECT_EQ(quantities(), (std::vector<std::uint32_t>{100, 50}));
    const PlacedItem& full = stacks[0];
    const PlacedItem& half = stacks[1];
    // Splitting 20 off the half stack makes a third stack.
    game.ok("bag.split " + std::to_string(half.item.uid.value) + " 20");
    EXPECT_EQ(quantities(), (std::vector<std::uint32_t>{100, 30, 20}));
    game.ok("assert.bag_quantity gold 150");
    // Dropping the 20 on the 30 merges them; the full stack takes nothing.
    const PlacedItem twenty = game.bag()[2];
    game.ok("bag.put " + std::to_string(twenty.item.uid.value) + " " + std::to_string(half.place.x) + " " +
            std::to_string(half.place.y) + " 0");
    game.despawn_removed();
    EXPECT_EQ(quantities(), (std::vector<std::uint32_t>{100, 50}));
    const std::string refused = game.refusal("bag.put " + std::to_string(half.item.uid.value) + " " +
                                             std::to_string(full.place.x) + " " + std::to_string(full.place.y) + " 0");
    EXPECT_NE(refused.find("stack is full"), std::string::npos) << refused;
    game.ok("assert.bag_items 2");
}

TEST(GridInventory, AClientOnlySendsItsRequestToTheServer) {
    Game game;
    game.spawn_body();
    game.tick();
    const auto uids = game.give({"sword"}, 0);
    game.app.world().resource<engine_api::NetInputQueue>().accepting = true;
    const std::string line = "bag.put " + std::to_string(uids[0].value) + " 2 0 0";
    game.ok(line);
    EXPECT_EQ(game.app.world().resource<engine_api::NetInputQueue>().lines, std::vector<std::string>{line});
    const auto sword = gameplay_api::placed_item(game.app.world(), uids[0]);
    if (!sword.has_value()) {
        FAIL() << "sword is empty";
    }
    EXPECT_EQ(sword->place.x, 0U) << "the client moved nothing";
    EXPECT_EQ(sword->place.y, 0U);
}

// New in C++ (no Rust test): the config is checked, splits are refused with the player's notice, the assertions say
// what they saw.
TEST(GridInventory, BadSplitsAndAssertionsAreExplained) {
    Game game;
    game.spawn_body();
    game.tick();
    const auto uids = game.give({"sword"}, 30);
    EXPECT_NE(
        game.refusal("bag.split " + std::to_string(uids[1].value) + " 30").find("split 1 to 29 off a stack of 30"),
        std::string::npos);
    EXPECT_NE(game.refusal("bag.split 9999 1").find("that item is not in your bag"), std::string::npos);
    EXPECT_NE(game.error_of("assert.bag_items 5").find("the bag holds 2 items [\"sword\", \"gold\"], expected 5"),
              std::string::npos);
    EXPECT_NE(game.error_of("assert.bag_quantity gold 9").find("the bag holds 30 gold, expected 9"), std::string::npos);
}

TEST(GridInventory, ABagWithoutCellsIsRefusedAtInstall) {
    engine_api::App app;
    app.insert_resource(GridInventoryConfig{.columns = 0, .rows = 3});
    EXPECT_THROW(install_grid_inventory(app), engine_api::FatalError);
}

}  // namespace
}  // namespace retreat::modules_grid_inventory::testing
