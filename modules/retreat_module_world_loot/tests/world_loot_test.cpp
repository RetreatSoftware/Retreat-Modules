// World loot with only the engine API and the contract: opening a pile in reach, taking an item into a hand-made bag,
// the pile following the window, closing by walking away, one looter at a time, the channel outside safe areas.
//
// Replaces the Rust tests of crates/retreat_module_world_loot/tests/world_loot/main.rs:
//   a_pile_in_reach_opens_its_items_can_be_taken_and_it_follows,
//   nothing_in_reach_or_someone_else_looting_is_a_notice, the_f_key_with_nothing_in_reach_is_silent,
//   closing_puts_back_what_was_dropped_into_the_window,
//   a_pile_kept_in_a_record_saves_there_so_taking_is_one_write_of_both,
//   an_item_taken_from_a_pile_is_heard_once_and_closing_is_silent, taking_is_silent_by_default,
//   a_too_loud_take_names_its_field, outside_a_safe_area_the_window_opens_only_when_the_channel_completes,
//   the_seconds_depend_on_what_the_pile_is_and_zero_opens_at_the_press,
//   moving_a_hit_an_attack_pressing_again_or_the_pile_going_cancel_the_channel.
// New: two_channels_on_one_pile_give_it_to_one, a_body_that_goes_frees_the_pile_with_everything_in_it.
#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"

namespace retreat::modules_world_loot {
namespace {

namespace api = engine_api;
using testing::bag_id;
using testing::loot_id;
using testing::LootApp;
using testing::sword;

// Ticks of the 3 s chest channel at 64 ticks a second (1.5 s drop: 96, 4 s corpse: 256).
constexpr int chest_ticks = 192;

TEST(WorldLoot, APileInReachOpensItsItemsCanBeTakenAndItFollows) {
    LootApp game;
    const auto ada = game.body("ada", 0, 0.0F);
    const auto heap = game.pile({sword(), sword()});
    game.ok("loot.open");
    game.ok("assert.loot_open");
    const auto items = game.items_in(loot_id("ada"));
    ASSERT_EQ(items.size(), 2U);
    EXPECT_GT(items[0].item.uid.value, 0U);
    EXPECT_GT(items[1].item.uid.value, 0U);
    EXPECT_EQ(game.opener(heap), testing::character("ada").id);
    game.take(items[0].item.uid, "ada");
    game.tick();
    game.ok("assert.loot_items rat_1 1");
    EXPECT_EQ(game.items_in(bag_id("ada")).size(), 1U);
    // Walking away closes it; the rest stays in the pile.
    game.stand(ada, 20.0F);
    game.tick();
    game.ok("assert.loot_closed");
    EXPECT_EQ(game.opener(heap), std::nullopt);
    const auto left = game.pile_items(heap);
    ASSERT_EQ(left.size(), 1U);
    EXPECT_EQ(left[0].uid, items[1].item.uid) << "the same item, the same uid";
}

TEST(WorldLoot, NothingInReachOrSomeoneElseLootingIsANotice) {
    LootApp game;
    const auto ada = game.body("ada", 0, 10.0F);
    game.pile({sword()});
    game.ok("loot.open");
    game.ok("assert.loot_closed");
    EXPECT_EQ(game.notice(ada), "there is nothing to loot here");
    // Bob opens it first; Ada, now near, is told someone else is looting it.
    game.body("bob", 1, 0.5F);
    game.play_as(1);
    game.ok("loot.open");
    game.ok("assert.loot_open");
    game.stand(ada, 1.5F);
    game.play_as(0);
    game.ok("loot.open");
    game.ok("assert.loot_closed");
    EXPECT_NE(game.notice(ada).find("someone else"), std::string::npos) << game.notice(ada);
}

TEST(WorldLoot, TheFKeyWithNothingInReachIsSilent) {
    LootApp game;
    const auto ada = game.body("ada", 0, 10.0F);
    game.pile({sword()});
    game.ok("loot.use");
    game.ok("assert.loot_closed");
    EXPECT_EQ(game.notice(ada), "");
    game.stand(ada, 0.5F);
    game.ok("loot.use");
    game.ticks(400);
    game.ok("assert.loot_open");
}

TEST(WorldLoot, ClosingPutsBackWhatWasDroppedIntoTheWindow) {
    LootApp game;
    game.body("ada", 0, 0.0F);
    const auto heap = game.pile({});
    const auto uids = gameplay_api::add_to_container(game.app.world(), {.value = 0}, bag_id("ada"),
                                                     {.unique = {sword()}, .stack = std::nullopt}, {});
    ASSERT_TRUE(uids.has_value());
    game.ok("loot.open");
    game.ok("loot.put " + std::to_string(uids->at(0).value) + " 0 0 0");
    game.ok("loot.close");
    game.ok("assert.loot_items rat_1 1");
    EXPECT_EQ(game.pile_items(heap).at(0).uid, uids->at(0));
    EXPECT_TRUE(game.items_in(bag_id("ada")).empty());
}

TEST(WorldLoot, APileKeptInARecordSavesThereSoTakingIsOneWriteOfBoth) {
    LootApp game;
    game.body("ada", 0, 0.0F);
    // A corpse: its two items already have uids and live in its own record.
    const engine_store::RecordKey key{.owner = "corpses/dev", .part = "c900"};
    const std::vector<gameplay_api::PlacedItem> placed{
        {.item = sword(900), .place = {.container = {}, .x = 0, .y = 0, .rotated = false}},
        {.item = sword(901), .place = {.container = {}, .x = 0, .y = 1, .rotated = false}}};
    engine_store::RecordBatch batch;
    batch.put(key, 1, gameplay_api::container_record(placed));
    ASSERT_TRUE(game.app.world().resource<engine_store::RecordStore>().write(batch).has_value());
    const auto heap = game.pile({sword(900), sword(901)});
    game.app.world().add<gameplay_api::LootPileRecord>(heap, gameplay_api::LootPileRecord{.key = key});
    game.ok("loot.open");
    const auto container = gameplay_api::container_of(game.app.world(), loot_id("ada"));
    if (!container.has_value()) {
        FAIL() << "the pile has no open window";
    }
    EXPECT_EQ(container->record_owner, "corpses/dev") << "the window saves to the corpse's record";
    game.take({900}, "ada");
    game.tick();
    EXPECT_EQ(game.saved("corpses/dev", "c900"), std::vector<std::uint64_t>{901});
    EXPECT_EQ(game.saved("character/ada-1", "test_bag"), std::vector<std::uint64_t>{900});
    game.ok("loot.close");
    EXPECT_EQ(game.pile_items(heap).size(), 1U);
    // The looter's own loot record was never written.
    const auto own = game.app.world().resource<engine_store::RecordStore>().read(
        {.owner = "character/ada-1", .part = std::string(loot_record_part)});
    ASSERT_TRUE(own.has_value());
    EXPECT_FALSE(own->has_value());
}

// Opens a pile of two swords and takes the first into the bag; returns the uids.
std::vector<gameplay_api::ItemUid> open_and_take_one(LootApp& game) {
    game.body("ada", 0, 0.0F);
    game.pile({sword(), sword()});
    game.ok("loot.open");
    game.tick();
    std::vector<gameplay_api::ItemUid> uids;
    for (const auto& placed : game.items_in(loot_id("ada"))) {
        uids.push_back(placed.item.uid);
    }
    game.take(uids.at(0), "ada");
    game.tick();
    return uids;
}

TEST(WorldLoot, AnItemTakenFromAPileIsHeardOnceAndClosingIsSilent) {
    WorldLootConfig config;
    config.take_sound = gameplay_api::SoundCue{.path = "sounds/loot.wav", .volume = 0.5F};
    LootApp game(true, config);
    const auto uids = open_and_take_one(game);
    EXPECT_EQ(game.heard(), std::vector<std::string>{"loot/" + std::to_string(uids.at(0).value)});
    game.ticks(10);
    EXPECT_TRUE(game.heard().empty()) << "a take is heard once";
    game.ok("loot.close");
    game.tick();
    game.ok("assert.loot_closed");
    EXPECT_TRUE(game.heard().empty());
}

TEST(WorldLoot, TakingIsSilentByDefault) {
    LootApp game;
    open_and_take_one(game);
    game.ok("assert.loot_items rat_1 1");
    EXPECT_TRUE(game.heard().empty());
}

TEST(WorldLoot, ATooLoudTakeNamesItsField) {
    api::App app;
    WorldLootConfig config;
    config.take_sound = gameplay_api::SoundCue{.path = "sounds/loot.wav", .volume = 99.0F};
    app.insert_resource(config);
    try {
        install_world_loot(app);
        FAIL() << "installed";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid WorldLootConfig: take_sound"), std::string::npos);
    }
}

TEST(WorldLoot, OutsideASafeAreaTheWindowOpensOnlyWhenTheChannelCompletes) {
    LootApp game(false);
    const auto ada = game.body("ada", 0, 0.0F);
    game.pile({sword()}, gameplay_api::LootLook::Chest);
    game.expect("loot.open");
    const auto* started = game.app.world().try_get<const gameplay_api::Channel>(ada);
    ASSERT_NE(started, nullptr);
    EXPECT_EQ(started->action, gameplay_api::ChannelAction::OpenLoot);
    EXPECT_EQ(started->total_ticks, static_cast<std::uint32_t>(chest_ticks));
    game.ticks(chest_ticks - 1);
    game.expect("assert.loot_closed");
    game.tick();
    EXPECT_FALSE(game.app.world().has<gameplay_api::Channel>(ada));
    game.expect("assert.loot_open");
}

TEST(WorldLoot, TheSecondsDependOnWhatThePileIsAndZeroOpensAtThePress) {
    LootApp game(false);
    const auto ada = game.body("ada", 0, 0.0F);
    game.pile({sword()});
    game.expect("loot.open");
    EXPECT_EQ(game.app.world().get<gameplay_api::Channel>(ada).total_ticks, 96U) << "a drop";
    WorldLootConfig config;
    config.chest_seconds = 0.0F;
    config.drop_seconds = 0.0F;
    LootApp instant(false, config);
    const auto bob = instant.body("ada", 0, 0.0F);
    instant.pile({sword()}, gameplay_api::LootLook::Chest);
    instant.expect("loot.open");
    EXPECT_FALSE(instant.app.world().has<gameplay_api::Channel>(bob));
    instant.expect("assert.loot_open");
}

TEST(WorldLoot, MovingAHitAnAttackPressingAgainOrThePileGoingCancelTheChannel) {
    struct Case {
        std::string text;
        std::function<void(LootApp&, api::Entity, api::Entity)> interrupt;
    };
    const std::vector<Case> cases{
        {.text = "Cancelled: you moved",
         .interrupt = [](LootApp& game, api::Entity ada, api::Entity) { game.stand(ada, 0.5F); }},
        {.text = "Cancelled: you were hit",
         .interrupt =
             [](LootApp& game, api::Entity ada, api::Entity) {
                 gameplay_api::write_message(game.app.world(),
                                             gameplay_api::HitApplied{.target = ada,
                                                                      .attacker = std::nullopt,
                                                                      .amount = 4,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .blocked = false,
                                                                      .remaining = 6});
             }},
        {.text = "Cancelled: you attacked",
         .interrupt =
             [](LootApp& game, api::Entity ada, api::Entity) {
                 gameplay_api::write_message(game.app.world(), gameplay_api::AttackStarted{.attacker = ada});
             }},
        {.text = "Cancelled", .interrupt = [](LootApp& game, api::Entity, api::Entity) { game.expect("loot.use"); }},
        {.text = "Cancelled: it is gone",
         .interrupt = [](LootApp& game, api::Entity, api::Entity heap) { game.app.world().despawn(heap); }}};
    for (const Case& test : cases) {
        LootApp game(false);
        const auto ada = game.body("ada", 0, 0.0F);
        const auto heap = game.pile({sword()}, gameplay_api::LootLook::Chest);
        game.expect("loot.open");
        game.ticks(40);
        ASSERT_TRUE(game.app.world().has<gameplay_api::Channel>(ada)) << test.text;
        test.interrupt(game, ada, heap);
        game.tick();
        EXPECT_FALSE(game.app.world().has<gameplay_api::Channel>(ada)) << test.text;
        EXPECT_EQ(game.app.world().get<gameplay_api::ChannelNotice>(ada).text, test.text);
        game.ticks(chest_ticks);
        game.expect("assert.loot_closed");
    }
}

TEST(WorldLoot, TwoChannelsOnOnePileGiveItToOne) {
    LootApp game(false);
    const auto ada = game.body("ada", 0, 0.0F);
    const auto bob = game.body("bob", 1, 0.5F);
    const auto heap = game.pile({sword()}, gameplay_api::LootLook::Chest);
    game.expect("loot.open");
    game.play_as(1);
    game.expect("loot.open");
    game.ticks(chest_ticks);
    EXPECT_EQ(game.opener(heap), testing::character("ada").id);
    EXPECT_EQ(game.items_in(loot_id("ada")).size(), 1U);
    EXPECT_TRUE(game.items_in(loot_id("bob")).empty());
    EXPECT_FALSE(game.app.world().has<gameplay_api::Channel>(ada));
    EXPECT_FALSE(game.app.world().has<gameplay_api::Channel>(bob));
    EXPECT_EQ(game.app.world().get<gameplay_api::ChannelNotice>(bob).text, "Cancelled: taken by someone");
}

TEST(WorldLoot, ABodyThatGoesFreesThePileWithEverythingInIt) {
    LootApp game;
    const auto ada = game.body("ada", 0, 0.0F);
    const auto heap = game.pile({sword(), sword()});
    game.ok("loot.open");
    game.app.world().add<api::RemoveNetEntity>(ada);
    game.tick();
    game.tick();
    EXPECT_EQ(game.opener(heap), std::nullopt);
    EXPECT_EQ(game.pile_items(heap).size(), 2U);
    EXPECT_TRUE(game.items_in(loot_id("ada")).empty());
}

}  // namespace
}  // namespace retreat::modules_world_loot
