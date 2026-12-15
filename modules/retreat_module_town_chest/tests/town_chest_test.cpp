// Ports of the Rust tests of retreat_module_town_chest (crates/retreat_module_town_chest/src/lib.rs and
// tests/town_chest/main.rs):
//   rows_keep_spare_room_below_the_lowest_item_and_never_fall_below_the_minimum
//   the_chest_opens_only_at_a_chest_spot
//   stored_items_stay_in_the_record_and_come_back_and_walking_away_closes_it
//   rows_grow_below_the_lowest_item_so_the_chest_has_no_limit
//   outside_a_safe_area_the_chest_neither_opens_nor_takes_items
//   two_worlds_with_the_chest_open_at_once_never_lose_or_copy_an_item
//   every_character_of_the_account_opens_the_same_chest
// plus the C++-only cases at the end.
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "harness.hpp"

namespace retreat::modules_town_chest::testing {
namespace {

gameplay_api::PlacedItem item_at(std::uint32_t y, std::uint32_t height, bool rotated) {
    return gameplay_api::PlacedItem{
        .item = gameplay_api::GridItem{.uid = {.value = 1},
                                       .base = "x",
                                       .rarity = "common",
                                       .affixes = {},
                                       .level_requirement = 1,
                                       .quantity = 1,
                                       .size = gameplay_api::UVec2{1, height}},
        .place = gameplay_api::ItemPlace{.container = {.value = "chest/a-1"}, .x = 0, .y = y, .rotated = rotated}};
}

TEST(TownChestRows, RowsKeepSpareRoomBelowTheLowestItemAndNeverFallBelowTheMinimum) {
    const TownChestConfig config;
    EXPECT_EQ(chest_rows(config, {}), 8U);
    const std::vector<gameplay_api::PlacedItem> high{item_at(2, 2, false)};
    EXPECT_EQ(chest_rows(config, high), 8U);
    const std::vector<gameplay_api::PlacedItem> low{item_at(10, 3, false)};
    EXPECT_EQ(chest_rows(config, low), 15U);
    const std::vector<gameplay_api::PlacedItem> turned{item_at(10, 3, true)};
    EXPECT_EQ(chest_rows(config, turned), 13U);
}

TEST(TownChest, TheChestOpensOnlyAtAChestSpot) {
    Game game;
    const auto started = game.start(5.0F, 0);
    const std::string why = game.refusal("chest.open");
    EXPECT_NE(why.find("walk up to a town chest"), std::string::npos) << why;
    game.move_body(started.body, 1.0F);
    game.ok("chest.open");
    game.ok("assert.chest_open");
    game.ok("chest.close");
    game.tick();
    game.ok("assert.chest_closed");
}

TEST(TownChest, StoredItemsStayInTheRecordAndComeBackAndWalkingAwayClosesIt) {
    Game game;
    const auto started = game.start(0.0F, 2);
    const ItemUid first = started.swords[0];
    game.ok("chest.open");
    game.ok("chest.put " + std::to_string(first.value) + " 3 0 1");
    game.ok("assert.chest_items 1");
    game.move_body(started.body, 9.0F);
    game.tick();
    game.ok("assert.chest_closed");
    EXPECT_FALSE(gameplay_api::placed_item(game.app.world(), first).has_value())
        << "a closed chest's items are only saved";
    game.move_body(started.body, 0.5F);
    game.ok("chest.open");
    const auto stored = gameplay_api::placed_item(game.app.world(), first);
    if (!stored.has_value()) {
        FAIL() << "back from the record";
    }
    EXPECT_EQ(stored->place.x, 3U);
    EXPECT_EQ(stored->place.y, 0U);
    EXPECT_TRUE(stored->place.rotated);
    // Back into the bag.
    const auto moved = gameplay_api::move_item(game.app.world(), PlayerId{.value = 0}, first, bag_id(), 5, 0, false);
    EXPECT_TRUE(moved.has_value()) << (moved ? "" : moved.error().message);
    game.ok("assert.chest_items 0");
}

TEST(TownChest, RowsGrowBelowTheLowestItemSoTheChestHasNoLimit) {
    Game game;
    const auto started = game.start(0.0F, 1);
    game.ok("chest.open");
    EXPECT_EQ(game.chest_rows_now(), 8U);
    // The last free rows (5..8 for a 3-high sword at row 5): the chest grows to 10.
    game.ok("chest.put " + std::to_string(started.swords[0].value) + " 0 5 0");
    game.tick();
    EXPECT_EQ(game.chest_rows_now(), 10U);
}

TEST(TownChest, OutsideASafeAreaTheChestNeitherOpensNorTakesItems) {
    Game game;
    game.app.world().resource<gameplay_api::MapAreas>().areas = {
        gameplay_api::Area{.id = {.value = "dungeon"},
                           .name = "Dungeon",
                           .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                           .min = gameplay_api::Vec2{-50.0F, -50.0F},
                           .max = gameplay_api::Vec2{50.0F, 50.0F},
                           .home = false}};
    const auto started = game.start(0.0F, 1);
    game.app.world().add<gameplay_api::InArea>(started.body, gameplay_api::InArea{.area = {.value = "dungeon"}});
    EXPECT_NE(game.refusal("chest.open").find("walk up to a town chest"), std::string::npos);
    game.ok("assert.chest_closed");
}

TEST(TownChest, TwoWorldsWithTheChestOpenAtOnceNeverLoseOrCopyAnItem) {
    // Ada plays in world one, Ann (same account) in world two, at the same time.
    const engine_store::SharedMemoryRecordBackend shared;
    Game one{engine_store::RecordStore(shared.share())};
    Game two{engine_store::RecordStore(shared.share())};
    const auto ada = one.start_as(PlayerId{.value = 0}, character_of_ada(1, "Ada"), 0.0F, 1).swords;
    const auto ann = two.start_as(PlayerId{.value = 0}, character_of_ada(2, "Ann"), 0.0F, 1).swords;
    ASSERT_EQ(ada.size(), 1U);
    ASSERT_EQ(ann.size(), 1U);
    EXPECT_NE(ada[0], ann[0]) << "uids are unique across worlds";
    one.ok("chest.open");
    two.ok("chest.open");
    // Ada stores her sword; Ann's window has not been read again yet and she drops on that spot.
    one.ok("chest.put " + std::to_string(ada[0].value) + " 0 0 0");
    const std::string why = two.refusal("chest.put " + std::to_string(ann[0].value) + " 0 0 0", "character_ada-2_1");
    EXPECT_NE(why.find("changed by another of your characters"), std::string::npos) << why;
    const ContainerId ann_chest = gameplay_api::container_id(ContainerKind::Chest, {.value = "ada-2"});
    const ContainerId ann_bag = gameplay_api::container_id(ContainerKind::Bag, {.value = "ada-2"});
    const auto ann_item = gameplay_api::placed_item(two.app.world(), ann[0]);
    const auto ada_item = gameplay_api::placed_item(two.app.world(), ada[0]);
    if (!ann_item.has_value() || !ada_item.has_value()) {
        FAIL() << "an item is gone";
    }
    EXPECT_EQ(ann_item->place.container, ann_bag);
    // The refusal showed her the chest as it is now: Ada's sword.
    EXPECT_EQ(ada_item->place.container, ann_chest);
    two.ok("chest.put " + std::to_string(ann[0].value) + " 1 0 0");
    two.ok("assert.chest_items 2");
    // Ada's open window shows Ann's sword after a moment.
    one.ticks(refresh_ticks);
    one.ok("assert.chest_items 2");
    // Ann takes Ada's sword into her bag; Ada's window loses it.
    const auto taken = gameplay_api::move_item(two.app.world(), PlayerId{.value = 0}, ada[0], ann_bag, 3, 0, false);
    EXPECT_TRUE(taken.has_value()) << (taken ? "" : taken.error().message);
    one.ticks(refresh_ticks);
    one.ok("assert.chest_items 1");
    EXPECT_FALSE(gameplay_api::placed_item(one.app.world(), ada[0]).has_value()) << "not in world one any more";
    // Every item is saved exactly once.
    const engine_store::RecordStore store(shared.share());
    EXPECT_EQ(saved_uids(store, "account/ada", std::string(chest_record_part)),
              std::vector<std::uint64_t>{ann[0].value});
    EXPECT_EQ(saved_uids(store, "character/ada-2", "test_bag"), std::vector<std::uint64_t>{ada[0].value});
    EXPECT_TRUE(saved_uids(store, "character/ada-1", "test_bag").empty());
}

TEST(TownChest, EveryCharacterOfTheAccountOpensTheSameChest) {
    Game game;
    const auto started = game.start(0.0F, 1);
    game.ok("chest.open");
    game.ok("chest.put " + std::to_string(started.swords[0].value) + " 0 0 0");
    const auto& store = game.app.world().resource<engine_store::RecordStore>();
    const auto account = store.read(RecordKey{.owner = "account/ada", .part = std::string(chest_record_part)});
    if (!account.has_value()) {
        FAIL() << "account is empty";
    }
    EXPECT_TRUE(account->has_value());
    const auto per_character =
        store.read(RecordKey{.owner = "character/ada-1", .part = std::string(chest_record_part)});
    if (!per_character.has_value()) {
        FAIL() << "per_character is empty";
    }
    EXPECT_FALSE(per_character->has_value());
    // Ann, another character of the account, standing at the chest too (a test only: in one world an account plays one
    // character at a time) cannot open the same chest a second time here.
    game.start_as(PlayerId{.value = 1}, character_of_ada(2, "Ann"), 0.5F, 0);
    game.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
    const std::string why = game.refusal("chest.open", "character_ada-2_1");
    EXPECT_NE(why.find("open for ada-1"), std::string::npos) << why;
    // Once Ada closed it, Ann opens it and finds Ada's sword. The engine keeps a removed entity a while as retired
    // (here by hand), and a retired chest does not count as open.
    game.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    game.ok("chest.close");
    game.retire_removed();
    game.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
    game.ok("chest.open");
    game.ok("assert.chest_items 1");
}

// C++ only: the panel shows Open while closed and Close while open, and only at a chest spot (or while open).
TEST(TownChest, ThePanelOffersOpenWhileClosedAndCloseWhileOpen) {
    Game game;
    const auto started = game.start(0.0F, 0);
    const auto entries = [&game]() {
        std::vector<std::string> ids;
        for (const auto& entry : game.app.world().resource<engine_api::UiPanels>().visible_entries(panel_id)) {
            ids.push_back(entry.id);
        }
        return ids;
    };
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_TRUE(game.app.world().resource<engine_api::UiPanels>().is_visible(panel_id));
    EXPECT_EQ(entries(), std::vector<std::string>{"open"});
    game.ok("chest.open");
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_EQ(entries(), std::vector<std::string>{"close"});
    game.ok("chest.close");
    game.tick();
    game.move_body(started.body, 8.0F);
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(game.app.world().resource<engine_api::UiPanels>().is_visible(panel_id));
}

// C++ only: a chest closes when its character stops playing, and an invalid config is a fatal start-up error.
TEST(TownChest, AChestClosesWithItsCharacterAndAnInvalidConfigIsFatal) {
    Game game;
    const auto started = game.start(0.0F, 0);
    game.ok("chest.open");
    game.app.world().despawn(started.body);
    game.tick();
    EXPECT_FALSE(gameplay_api::container_entity(game.app.world(), chest_id()).has_value());
    engine_api::App bad;
    bad.world().insert_resource(TownChestConfig{.columns = 0});
    EXPECT_THROW(install_town_chest(bad), engine_api::FatalError);
}

}  // namespace
}  // namespace retreat::modules_town_chest::testing
