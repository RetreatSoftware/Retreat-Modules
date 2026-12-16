// Dungeon chests with only the contract: placed and filled, experience once per fill and character, a refill some time
// after the first opening.
//
// Replaces the Rust tests (tests/dungeon_chests/main.rs):
// - every_fill_gives_experience_once_and_refills_after_the_opening
// - an_open_chest_waits_to_refill_and_refill_now_skips_the_timer
// - a_reset_dungeon_fills_its_chests_again_at_once
// Added: a chest of an unknown kind is skipped with an error; a client never places chests.
#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_module_dungeon_chests/module.hpp"

namespace retreat::modules_dungeon_chests {
namespace {

namespace api = engine_api;

// XpAwarded is written and cleared within a tick, so a system keeps it.
struct Xp {
    std::vector<std::pair<api::Entity, std::uint32_t>> awards;
};

void collect(api::World& world) {
    for (const auto& award : gameplay_api::read_messages<gameplay_api::XpAwarded>(world)) {
        world.resource<Xp>().awards.emplace_back(award.body, award.amount);
    }
}

gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = gameplay_api::UVec2{1, 1};
    gold.max_stack = 100;
    gameplay_api::GridItemCatalog data;
    data.bases = {gold};
    data.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    return data;
}

class Game {
public:
    Game() {
        api::World& world = app.world();
        world.insert_resource(api::SimulationRng::from_seed(2));
        world.insert_resource(catalog());
        world.insert_resource(gameplay_api::LootTables{
            .tables = {gameplay_api::LootTable{.id = "chest", .items = {0, 0}, .gold = {150, 150}, .bases = {}}},
            .gold_base = "gold"});
        world.insert_resource(DungeonChestsConfig{.kinds = {ChestKind{.id = "small",
                                                                      .title = "Chest",
                                                                      .loot_table = "chest",
                                                                      .item_level = 1,
                                                                      .xp = 60,
                                                                      .refill_seconds = 1.0F}},
                                                  .reach = 1.8F});
        world.insert_resource(Xp{});
        install_dungeon_chests(app);
        app.add_system(
            api::Schedule::FixedUpdate,
            api::system_desc("test.collect", &collect, {}, {}, {std::string(gameplay_api::gameplay_progress_set)}));
        EXPECT_TRUE(app.finish().has_value());
        world.resource<gameplay_api::ChestSpots>().spots = {
            {.name = "hall", .kind = "small", .feet = {10.0F, 0.0F, 0.0F}, .yaw = 0.0F}};
    }

    api::World& world() {
        return app.world();
    }
    void tick() {
        app.run_fixed_tick();
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) {
            tick();
        }
    }
    api::Entity pile() {
        const auto found = world().find_by_name("loot_chest_hall");
        EXPECT_TRUE(found.has_value());
        return found.value_or(api::Entity{});
    }
    api::Entity opener(const std::string& name) {
        const auto body = world().spawn_named(name);
        EXPECT_TRUE(body.has_value());
        world().add<gameplay_api::PlayingCharacter>(
            *body, gameplay_api::PlayingCharacter{.id = {name + "-1"}, .name = name, .account = {name}});
        return *body;
    }
    void open(api::Entity chest, api::Entity body) {
        gameplay_api::write_message(world(), gameplay_api::LootPileOpened{.pile = chest, .body = body});
        tick();
    }
    void ok(const std::string& line) {
        const auto result = api::run_command_line(world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
    }
    std::uint32_t items(api::Entity chest) {
        return world().get<gameplay_api::LootPile>(chest).items;
    }

    api::App app;
};

using Awards = std::vector<std::pair<api::Entity, std::uint32_t>>;

TEST(DungeonChests, EveryFillGivesExperienceOnceAndRefillsAfterTheOpening) {
    Game game;
    game.tick();
    const auto chest = game.pile();
    EXPECT_EQ(game.items(chest), 2U) << "150 gold";
    const auto ada = game.opener("ada");
    const auto bob = game.opener("bob");
    game.open(chest, ada);
    game.open(chest, bob);
    game.open(chest, ada);
    EXPECT_EQ(game.world().resource<Xp>().awards, (Awards{{ada, 60}, {bob, 60}})) << "every character once per fill";
    // Emptied by Ada; one second after her opening it fills again.
    gameplay_api::set_loot_pile_contents(game.world(), chest, {});
    game.ticks(70);
    game.ok("assert.chest_refills hall 2");
    EXPECT_EQ(game.items(chest), 2U);
    game.open(chest, bob);
    EXPECT_EQ(game.world().resource<Xp>().awards, (Awards{{ada, 60}, {bob, 60}, {bob, 60}}))
        << "again after the refill";
}

TEST(DungeonChests, AnOpenChestWaitsToRefillAndRefillNowSkipsTheTimer) {
    Game game;
    game.tick();
    const auto chest = game.pile();
    const auto ada = game.opener("ada");
    game.open(chest, ada);
    game.world().get<gameplay_api::LootPile>(chest).opened_by = gameplay_api::CharacterId{"ada-1"};
    game.ticks(100);
    game.ok("assert.chest_refills hall 1");
    game.world().get<gameplay_api::LootPile>(chest).opened_by.reset();
    game.ok("chests.refill_now");
    game.tick();
    game.ok("assert.chest_refills hall 2");
}

TEST(DungeonChests, AResetDungeonFillsItsChestsAgainAtOnce) {
    Game game;
    game.world().insert_resource(gameplay_api::MapAreas{
        .areas = {{.id = {"dungeon"},
                   .name = "Dungeon",
                   .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                   .min = {0.0F, -50.0F},
                   .max = {50.0F, 50.0F},
                   .home = false}}});
    game.tick();
    const auto chest = game.pile();
    const auto ada = game.opener("ada");
    game.open(chest, ada);
    gameplay_api::set_loot_pile_contents(game.world(), chest, {});
    game.tick();
    game.ok("assert.chest_refills hall 1");
    gameplay_api::write_message(game.world(), gameplay_api::DungeonReset{.area = {"dungeon"}});
    game.tick();
    game.ok("assert.chest_refills hall 2");
    EXPECT_EQ(game.items(chest), 2U) << "150 gold again";
    // The fill's experience can be had again.
    game.open(chest, ada);
    EXPECT_EQ(game.world().resource<Xp>().awards.size(), 2U);
}

TEST(DungeonChests, ASpotOfAnUnknownKindGetsNoChest) {
    Game game;
    game.world().resource<gameplay_api::ChestSpots>().spots.push_back(
        {.name = "odd", .kind = "huge", .feet = {20.0F, 0.0F, 0.0F}, .yaw = 0.0F});
    game.tick();
    EXPECT_TRUE(game.world().find_by_name("loot_chest_hall").has_value());
    EXPECT_FALSE(game.world().find_by_name("loot_chest_odd").has_value());
    const auto failed = api::run_command_line(game.world(), "assert.chest_refills odd 1");
    ASSERT_FALSE(failed.has_value());
    EXPECT_NE(failed.error().message.find("no chest at spot `odd`"), std::string::npos);
}

TEST(DungeonChests, ChestsArePlacedOnceAndAWrongFillCountIsReported) {
    Game game;
    game.ticks(5);
    EXPECT_EQ(game.world().holders_of<DungeonChest>().size(), 1U);
    const auto failed = api::run_command_line(game.world(), "assert.chest_refills hall 3");
    ASSERT_FALSE(failed.has_value());
    EXPECT_NE(failed.error().message.find("filled 1 times, expected 3"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_dungeon_chests
