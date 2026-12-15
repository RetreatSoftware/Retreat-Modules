// Ports of the Rust tests of retreat_module_corpse_loot (crates/retreat_module_corpse_loot/tests/corpse_loot/main.rs):
//   a_death_moves_everything_carried_and_worn_into_a_corpse_in_one_write
//   a_monster_death_leaves_no_corpse
//   when_its_time_is_over_the_corpse_and_what_is_left_are_gone
//   corpses_come_back_after_a_restart
//   a_reset_dungeon_ends_its_corpses_at_once_with_their_records
// plus the C++-only cases at the end.
#include <gtest/gtest.h>

#include <utility>

#include "harness.hpp"

namespace retreat::modules_corpse_loot::testing {
namespace {

TEST(CorpseLoot, ADeathMovesEverythingCarriedAndWornIntoACorpseInOneWrite) {
    Game game;
    const auto body = game.ada_with_items();
    const RecordKey bag{.owner = "character/ada-1", .part = "test_bag"};
    const RecordKey equipment{.owner = "character/ada-1", .part = "test_equipment"};
    EXPECT_EQ(game.record_items(bag), std::optional<std::size_t>(2));
    EXPECT_EQ(game.record_items(equipment), std::optional<std::size_t>(1));
    game.die(body, gameplay_api::CombatFaction::player());
    EXPECT_EQ(game.record_items(bag), std::optional<std::size_t>(0)) << "the bag is empty";
    EXPECT_EQ(game.record_items(equipment), std::optional<std::size_t>(0)) << "nothing is worn";
    const auto found = game.corpses();
    ASSERT_EQ(found.size(), 1U);
    EXPECT_EQ(found[0].pile.title, "Ada's corpse");
    EXPECT_EQ(found[0].pile.look, gameplay_api::LootLook::Corpse);
    EXPECT_EQ(found[0].item_count, 3U);
    EXPECT_EQ(found[0].position, (gameplay_api::Vec3{500.0F, 0.0F, 3.0F})) << "where the body fell";
    EXPECT_EQ(found[0].record.key.owner, "corpses/dev");
    EXPECT_EQ(game.record_items(found[0].record.key), std::optional<std::size_t>(3)) << "the corpse's record";
    // The items left the character's containers.
    EXPECT_TRUE(
        gameplay_api::container_items(game.app.world(), gameplay_api::container_id(ContainerKind::Bag, ada().id))
            .empty());
    EXPECT_EQ(game.error_of("assert.corpses 1"), "");
}

TEST(CorpseLoot, AMonsterDeathLeavesNoCorpse) {
    Game game;
    const auto body = game.ada_with_items();
    game.die(body, gameplay_api::CombatFaction::monster());
    EXPECT_TRUE(game.corpses().empty());
}

TEST(CorpseLoot, WhenItsTimeIsOverTheCorpseAndWhatIsLeftAreGone) {
    Game game;
    const auto body = game.ada_with_items();
    game.die(body, gameplay_api::CombatFaction::player());
    const RecordKey key = game.corpses()[0].record.key;
    for (int tick = 0; tick < 70; ++tick) {
        game.tick();
    }
    EXPECT_TRUE(game.corpses().empty());
    EXPECT_EQ(game.record_items(key), std::nullopt) << "its record is deleted";
    const auto info = game.app.world().resource<engine_store::RecordStore>().read(
        RecordKey{.owner = key.owner, .part = key.part + "-info"});
    if (!info.has_value()) {
        FAIL() << "info is empty";
    }
    EXPECT_FALSE(info->has_value());
}

TEST(CorpseLoot, CorpsesComeBackAfterARestart) {
    Game game;
    const auto body = game.ada_with_items();
    game.die(body, gameplay_api::CombatFaction::player());
    Game again(std::move(game.app.world().resource<engine_store::RecordStore>()));
    again.tick();
    const auto found = again.corpses();
    ASSERT_EQ(found.size(), 1U);
    EXPECT_EQ(found[0].pile.title, "Ada's corpse");
    EXPECT_EQ(found[0].item_count, 3U);
    EXPECT_EQ(found[0].position, (gameplay_api::Vec3{500.0F, 0.0F, 3.0F}));
    // Another world's server does not bring it back.
    Game other(std::move(again.app.world().resource<engine_store::RecordStore>()), "two");
    other.tick();
    EXPECT_TRUE(other.corpses().empty());
}

TEST(CorpseLoot, AResetDungeonEndsItsCorpsesAtOnceWithTheirRecords) {
    Game game;
    game.app.world().resource<gameplay_api::MapAreas>().areas = {
        gameplay_api::Area{.id = {.value = "dungeon"},
                           .name = "Dungeon",
                           .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                           .min = gameplay_api::Vec2{450.0F, -50.0F},
                           .max = gameplay_api::Vec2{550.0F, 50.0F},
                           .home = false}};
    const auto body = game.ada_with_items();
    game.die(body, gameplay_api::CombatFaction::player());
    const RecordKey key = game.corpses()[0].record.key;
    gameplay_api::write_message(game.app.world(), gameplay_api::DungeonReset{.area = {.value = "elsewhere"}});
    game.tick();
    EXPECT_EQ(game.corpses().size(), 1U) << "another area's reset changes nothing";
    gameplay_api::write_message(game.app.world(), gameplay_api::DungeonReset{.area = {.value = "dungeon"}});
    game.tick();
    EXPECT_TRUE(game.corpses().empty());
    EXPECT_EQ(game.record_items(key), std::nullopt) << "its record is deleted";
}

// C++ only: a death of someone who plays no saved character leaves no corpse, and a count that is not true fails.
TEST(CorpseLoot, ABodyWithoutACharacterLeavesNothingAndTheAssertionCountsWhatIsSeen) {
    Game game;
    const auto nobody = game.app.world().spawn_named("npc");
    if (!nobody.has_value()) {
        FAIL() << "nobody is empty";
    }
    game.app.world().add<engine_api::Transform>(*nobody, engine_api::Transform{});
    game.die(*nobody, gameplay_api::CombatFaction::player());
    EXPECT_TRUE(game.corpses().empty());
    EXPECT_EQ(game.error_of("assert.corpses 0"), "");
    EXPECT_NE(game.error_of("assert.corpses 1").find("0 corpses are seen, expected 1"), std::string::npos);
}

// C++ only: the corpse's description record is written first, with the title and the place.
TEST(CorpseLoot, TheDescriptionRecordHoldsTheTitleAndThePlace) {
    Game game;
    const auto body = game.ada_with_items();
    game.die(body, gameplay_api::CombatFaction::player());
    const RecordKey key = game.corpses()[0].record.key;
    const auto info = game.app.world().resource<engine_store::RecordStore>().read(
        RecordKey{.owner = key.owner, .part = key.part + "-info"});
    if (!info.has_value() || !info->has_value()) {
        FAIL() << "info is empty";
    }
    EXPECT_EQ((*info)->version, 1U);
    EXPECT_EQ((*info)->data["title"], "Ada's corpse");
    ASSERT_EQ((*info)->data["feet"].size(), 3U);
    EXPECT_EQ((*info)->data["feet"][0], 500.0);
    EXPECT_EQ((*info)->data["feet"][2], 3.0);
}

}  // namespace
}  // namespace retreat::modules_corpse_loot::testing
