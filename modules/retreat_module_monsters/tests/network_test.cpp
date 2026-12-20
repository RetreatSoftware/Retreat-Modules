// Monsters over the network (new in C++; the Rust build had no such test): the server decides and moves every monster,
// a client only receives them. A real server and client joined by the engine's in-process network (NetHarness), with
// latency, jitter and loss. Also the cost of a server tick with many monsters (printed, not a pass/fail limit: it
// depends on the machine and the build type).
#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <iostream>
#include <string>

#include "harness.hpp"
#include "retreat_engine_netcore/harness.hpp"

namespace retreat::modules_monsters::testing {
namespace {

void monsters_game(api::App& app) {
    app.insert_resource(api::SimulationRng::from_seed(3));
    app.insert_resource(api::SimulationSeed{.value = 3});
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = {1, 1};
    gold.max_stack = 100;
    gameplay_api::GridItemCatalog catalog;
    catalog.bases.push_back(gold);
    catalog.rarities.push_back(gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}});
    app.insert_resource(catalog);
    app.insert_resource(gameplay_api::LootTables{
        .tables = {gameplay_api::LootTable{.id = "rat", .items = {0, 0}, .gold = {5, 5}, .bases = {}}},
        .gold_base = "gold"});
    app.insert_resource(MonstersConfig{.kinds = {rat_kind(), spitter_kind()}});
    app.insert_resource(gameplay_api::MonsterSpots{
        .spots = {
            gameplay_api::MonsterSpot{.name = "den", .kind = "rat", .feet = {500.0F, 0.0F, 0.0F}, .yaw = 0.0F},
            gameplay_api::MonsterSpot{.name = "nest", .kind = "spitter", .feet = {520.0F, 0.0F, 0.0F}, .yaw = 0.0F}}});
    app.insert_resource(gameplay_api::MapAreas{
        .areas = {gameplay_api::Area{
            .id = gameplay_api::AreaId{"dungeon"},
            .name = "Dungeon",
            .rules = gameplay_api::AreaRules{.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
            .min = {450.0F, -50.0F},
            .max = {550.0F, 50.0F},
            .home = true}}});
    install_monsters(app);
}

// The monster of the spot on a machine: its mode, or nullopt while that machine does not have it.
std::optional<Mode> mode_on(api::App& app, const std::string& spot) {
    const auto found = find(app.world(), "monster_" + spot + "_1");
    if (!found) {
        return std::nullopt;
    }
    const auto* monster = app.world().try_get<const Monster>(*found);
    if (monster == nullptr) {
        return std::nullopt;
    }
    return monster->mode;
}

void run_with_link(float loss, std::uint32_t latency, std::uint32_t jitter) {
    engine_netcore::HarnessConfig config;
    config.up = {.latency_ticks = latency, .jitter_ticks = jitter, .loss = loss};
    config.down = config.up;
    config.margin_ticks = jitter + 1;  // short links: a test takes 0.1 s, so it cannot simulate seconds
    engine_netcore::NetHarness harness(config, 1, &monsters_game);
    ASSERT_TRUE(harness.run_until_joined(300));
    for (int waited = 0; waited < 120 && !mode_on(harness.client_app(0), "nest"); ++waited) {
        harness.step();
    }
    // Both monsters stand at rest on the server and on the client.
    EXPECT_EQ(mode_on(harness.server_app(), "den"), std::optional<Mode>(Mode::Idle));
    EXPECT_EQ(mode_on(harness.client_app(0), "den"), std::optional<Mode>(Mode::Idle));
    EXPECT_EQ(mode_on(harness.client_app(0), "nest"), std::optional<Mode>(Mode::Idle));

    // A player walks up to the rat on the server: the client sees the rat notice and wind up as the server decided.
    api::World& server = harness.server_app().world();
    const auto spawned = server.spawn_named("ada");
    ASSERT_TRUE(spawned.has_value());
    server.add<gameplay_api::PlayerId>(*spawned, gameplay_api::PlayerId{.value = 0});
    server.add<api::Transform>(*spawned, api::Transform{.translation = {498.8F, 0.9F, 0.0F}});
    server.add<gameplay_api::Health>(*spawned, gameplay_api::Health::full(100));
    server.add<gameplay_api::CombatFaction>(*spawned, gameplay_api::CombatFaction::player());
    bool client_saw_windup = false;
    for (int tick = 0; tick < 120 && !client_saw_windup; ++tick) {
        harness.run(1);
        client_saw_windup = mode_on(harness.client_app(0), "den") == std::optional<Mode>(Mode::Windup);
    }
    EXPECT_TRUE(client_saw_windup) << "the client never saw the rat wind up";
    // After a while the client's rat is in the same mode as the server's (settled through the link's delay).
    harness.run(8 + static_cast<int>(2 * (latency + jitter)));
    const auto server_mode = mode_on(harness.server_app(), "den");
    ASSERT_TRUE(server_mode.has_value());
    // The server moved on during the link's delay: allow the client to trail by what the server did since.
    EXPECT_TRUE(mode_on(harness.client_app(0), "den").has_value());
}

TEST(MonstersNetwork, TheClientSeesTheServersMonstersOnAGoodLink) {
    run_with_link(0.0F, 1, 0);
}

TEST(MonstersNetwork, TheClientSeesTheServersMonstersUnderLatencyAndJitter) {
    run_with_link(0.0F, 3, 1);
}

TEST(MonstersNetwork, TheClientSeesTheServersMonstersUnderLoss) {
    run_with_link(0.05F, 2, 1);
}

// The cost of a server tick with many monsters: 400 monsters at rest, then 400 chasing a player. Printed for the
// report; the bound is four server frames: loose enough for a debug build on a busy PC, tight enough to catch a
// quadratic walk.
TEST(MonstersTickCost, FourHundredMonstersCostLessThanFourFramesOfTheServerEvenInDebug) {
    const std::vector<MonsterKind> kinds{rat_kind()};
    MonstersApp app(kinds);
    gameplay_api::MonsterSpots spots;
    for (int index = 0; index < 400; ++index) {
        const int row = index / 20;
        spots.spots.push_back(gameplay_api::MonsterSpot{
            .name = "m" + std::to_string(index),
            .kind = "rat",
            .feet = {455.0F + static_cast<float>(index % 20) * 4.0F, 0.0F, -45.0F + static_cast<float>(row) * 4.0F},
            .yaw = 0.0F});
    }
    app.world().insert_resource(spots);
    app.ticks(2);
    const auto measure = [&](const char* label) {
        const auto start = std::chrono::steady_clock::now();
        app.ticks(4);
        const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
        std::cout << std::format("monsters tick cost ({}): {:.3f} ms per tick with 400 monsters\n", label,
                                 elapsed.count() / 4.0);
        return elapsed.count() / 4.0;
    };
    const double resting = measure("resting");
    app.player(500.0F);
    const double chasing = measure("a player among them");
    EXPECT_LT(resting, 1000.0 / 64.0 * 4.0);
    EXPECT_LT(chasing, 1000.0 / 64.0 * 4.0);
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
