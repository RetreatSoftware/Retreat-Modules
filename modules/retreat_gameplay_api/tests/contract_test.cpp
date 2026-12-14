// Replaces `the_contract_registers_the_shared_net_state` and `adding_the_contract_twice_registers_everything_once`.
#include "retreat_gameplay_api/contract.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::gameplay_api {
namespace {

TEST(GameplayContract, RegistersTheSharedNetState) {
    engine_api::App app;
    add_gameplay_contract(app);
    std::vector<std::string> ids;
    for (const auto& [id, type] : app.world().resource<engine_api::NetStateRegistry>().by_id) {
        ids.push_back(id);
    }
    const std::vector<std::string> expected = {// The contract's networking types bring the engine's own shared state.
                                               "engine.intangible",
                                               "engine.pose",
                                               "gameplay.ability_cooldowns",
                                               "gameplay.active_buffs",
                                               "gameplay.announcement",
                                               "gameplay.attack_slow",
                                               "gameplay.channel",
                                               "gameplay.channel_notice",
                                               "gameplay.character_level",
                                               "gameplay.character_progress",
                                               "gameplay.character_stats",
                                               "gameplay.container_footer",
                                               "gameplay.entry_gate",
                                               "gameplay.faction",
                                               "gameplay.forced_motion",
                                               "gameplay.grid_item",
                                               "gameplay.guard",
                                               "gameplay.health",
                                               "gameplay.hit_stun",
                                               "gameplay.in_area",
                                               "gameplay.inventory",
                                               "gameplay.item_container",
                                               "gameplay.item_notice",
                                               "gameplay.item_place",
                                               "gameplay.kill_log",
                                               "gameplay.known_abilities",
                                               "gameplay.last_pickup",
                                               "gameplay.lingering",
                                               "gameplay.look",
                                               "gameplay.loot_pile",
                                               "gameplay.map_marker",
                                               "gameplay.match",
                                               "gameplay.party_member",
                                               "gameplay.player",
                                               "gameplay.playing_character",
                                               "gameplay.projectile",
                                               "gameplay.protection",
                                               "gameplay.respawn",
                                               "gameplay.scoreboard",
                                               "gameplay.shop_price",
                                               "gameplay.shown_actions",
                                               "gameplay.shown_equipment",
                                               "gameplay.sprinting",
                                               "gameplay.stop_sprint",
                                               "gameplay.vitals",
                                               "gameplay.wallet",
                                               "gameplay.weapons",
                                               "net.server_driven"};
    EXPECT_EQ(ids, expected);
}

TEST(GameplayContract, AddingItTwiceRegistersEverythingOnce) {
    engine_api::App app;
    add_gameplay_contract(app);
    app.world().resource<SpawnPoints>().points.push_back({.feet = {}, .yaw = 0.0F});
    add_gameplay_contract(app);
    EXPECT_EQ(app.world().resource<SpawnPoints>().points.size(), 1U);
    ASSERT_TRUE(app.finish().has_value());
    write_message(app.world(), MatchRestarted{});
    EXPECT_EQ(read_messages<MatchRestarted>(app.world()).size(), 1U);
    app.run_fixed_tick();
    EXPECT_TRUE(read_messages<MatchRestarted>(app.world()).empty());
}

TEST(GameplayContract, BadGameDataIsRefusedOnAnyCall) {
    engine_api::App app;
    add_gameplay_contract(app);
    app.world().resource<ItemCatalog>().items = {
        {.id = {.value = "x"}, .name = "X", .kind = ItemKind::heal(1), .max_count = 0}};
    EXPECT_THROW(add_gameplay_contract(app), engine_api::FatalError);
}

}  // namespace
}  // namespace retreat::gameplay_api
