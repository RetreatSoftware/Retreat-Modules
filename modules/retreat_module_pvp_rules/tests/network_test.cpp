// The kill reveal over the network (new in C++): the server decides a player kill, and a client that is not involved
// sees the mark follow the killer, with latency, jitter and loss. A real server and client joined by the engine's
// in-process network (NetHarness).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_pvp_rules/module.hpp"

namespace retreat::modules_pvp_rules {
namespace {

namespace api = engine_api;
using gameplay_api::CombatFaction;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

void pvp_game(api::App& app) {
    app.insert_resource(PvpRulesConfig{.reveal_seconds = 0.6F, .follow_killer = true});
    install_pvp_rules(app);
}

api::Entity fighter(api::World& world, const std::string& name, float x) {
    const api::Entity entity = world.spawn_named(name).value_or(api::Entity{});
    world.add<CombatFaction>(entity, CombatFaction::player());
    world.add<api::Transform>(entity, api::Transform{.translation = {x, 0.9F, 0.0F}});
    return entity;
}

[[nodiscard]] std::string error_of(api::App& app, const std::string& line) {
    const auto result = api::run_command_line(app.world(), line);
    return result ? std::string() : result.error().message;
}

// The place of the first kill reveal this machine has.
[[nodiscard]] std::optional<Vec3> reveal_place(api::App& app) {
    std::optional<Vec3> place;
    app.world().for_each_named_in_name_order<const gameplay_api::MapMarker, const api::NetPose>(
        [&](api::Entity entity, const gameplay_api::MapMarker& marker, const api::NetPose& pose) {
            const bool gone =
                app.world().has<api::RetiredEntity>(entity) || app.world().has<api::RemoveNetEntity>(entity);
            if (marker.kind == gameplay_api::MarkerKind::KillReveal && !gone && !place) {
                place = pose.translation;
            }
        });
    return place;
}

void expect_every_client_sees_the_kill_reveal(float loss) {
    api::World* server_world = nullptr;
    engine_netcore::HarnessConfig config;
    // A short link (1 tick, one of jitter: lines still swap places) and a 0.6 s reveal: a test takes 0.1 s, so it cannot
    // simulate seconds (the rules are the same at any length).
    config.margin_ticks = 2;
    config.seed = 9;
    config.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
    config.down = config.up;
    engine_netcore::NetHarness harness(config, 1, &pvp_game);
    ASSERT_TRUE(harness.run_until_joined(300));
    server_world = &harness.server_app().world();
    // The joined player is the bystander; two other fighters fight on the server.
    const PlayerId bystander{.value = harness.client(0).id()};
    const api::Entity body = fighter(*server_world, gameplay_api::player_entity_name(bystander), 0.0F);
    server_world->add<PlayerId>(body, bystander);
    const api::Entity killer = fighter(*server_world, "killer", 10.0F);
    const api::Entity victim = fighter(*server_world, "victim", 12.0F);
    // Runs on until `done`, at most 120 ticks (a wait that ends by the state, not by a guess of how long it takes).
    const auto until = [&](const auto& done) {
        for (int i = 0; i < 120 && !done(); ++i) {
            harness.step();
        }
        return done();
    };
    harness.run(6);  // the bystander's body reaches the client
    EXPECT_FALSE(reveal_place(harness.client_app(0)).has_value());
    gameplay_api::write_message(
        *server_world,
        gameplay_api::CombatantDied{.victim = victim, .faction = CombatFaction::player(), .killer = killer});
    EXPECT_TRUE(until([&] { return reveal_place(harness.client_app(0)).has_value(); }));
    ASSERT_TRUE(reveal_place(harness.server_app()).has_value()) << "the server made the reveal";
    EXPECT_EQ(error_of(harness.server_app(), "assert.kill_reveals 1"), "");
    // The client has it, near the killer.
    const auto seen = reveal_place(harness.client_app(0));
    ASSERT_TRUE(seen.has_value()) << "the client has the reveal";
    EXPECT_NEAR(seen.value_or(Vec3{}).x, 10.0F, 0.5F);
    EXPECT_EQ(error_of(harness.client_app(0), "assert.kill_reveals_seen 1"), "");
    // The mark follows the killer while it moves.
    server_world->get<api::Transform>(killer).translation = {20.0F, 0.9F, 0.0F};
    EXPECT_TRUE(until([&] {
        const auto here = reveal_place(harness.client_app(0));
        return here && here->x > 15.0F;
    }));
    const auto moved = reveal_place(harness.client_app(0));
    ASSERT_TRUE(moved.has_value());
    EXPECT_NEAR(moved.value_or(Vec3{}).x, 20.0F, 0.5F);
    // After its 0.6 s the mark is gone on both machines, and the client still remembers having seen it.
    EXPECT_TRUE(until([&] { return !reveal_place(harness.server_app()) && !reveal_place(harness.client_app(0)); }));
    EXPECT_FALSE(reveal_place(harness.server_app()).has_value());
    EXPECT_FALSE(reveal_place(harness.client_app(0)).has_value());
    EXPECT_EQ(error_of(harness.client_app(0), "assert.kill_reveals_seen 1"), "");
}

TEST(PvpRulesNetwork, EveryClientSeesTheKillRevealFollowTheKillerUnderLatency) {
    expect_every_client_sees_the_kill_reveal(0.0F);
}

TEST(PvpRulesNetwork, EveryClientSeesTheKillRevealFollowTheKillerUnderLatencyAndLoss) {
    expect_every_client_sees_the_kill_reveal(0.08F);
}

}  // namespace
}  // namespace retreat::modules_pvp_rules
