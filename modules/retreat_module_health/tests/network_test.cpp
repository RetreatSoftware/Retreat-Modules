// Health over the network (new in C++; the Rust build checked it in Retreat-Arena): the server decides, the client
// is told. A real server and client joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_module_health/module.hpp"

namespace retreat::modules_health {
namespace {

void health_game(engine_api::App& app) {
    install_health(app);
}

// Hit points of player 1 on a machine; -1 while it does not have them.
[[nodiscard]] int hit_points(engine_api::App& app) {
    const auto player = app.world().find_by_name("player_1");
    if (!player) {
        return -1;
    }
    const auto* health = app.world().try_get<const gameplay_api::Health>(*player);
    return health == nullptr ? -1 : static_cast<int>(health->current());
}

[[nodiscard]] bool counting_down_to_respawn(engine_api::App& app) {
    const auto player = app.world().find_by_name("player_1");
    return player && app.world().has<gameplay_api::RespawnTimer>(*player);
}

[[nodiscard]] std::string run_line(engine_api::App& app, const std::string& line) {
    const auto result = engine_api::run_command_line(app.world(), line);
    return result ? std::string{} : result.error().message;
}

TEST(HealthNetwork, TheClientSeesDamageDeathAndRespawnDecidedByTheServer) {
    engine_netcore::HarnessConfig config;
    config.up = {.latency_ticks = 3, .jitter_ticks = 1, .loss = 0.0F};
    config.down = config.up;
    engine_netcore::NetHarness harness(config, 1, &health_game);
    ASSERT_TRUE(harness.run_until_joined(600));
    ASSERT_EQ(run_line(harness.server_app(), "health.add_dummy 1"), "");
    harness.run(100);
    EXPECT_EQ(hit_points(harness.client_app(0)), 100);

    ASSERT_EQ(run_line(harness.server_app(), "health.damage 1 60"), "");
    harness.run(30);
    EXPECT_EQ(hit_points(harness.client_app(0)), 40);

    ASSERT_EQ(run_line(harness.server_app(), "health.damage 1 40"), "");
    harness.run(30);
    EXPECT_EQ(hit_points(harness.client_app(0)), 0);
    EXPECT_TRUE(counting_down_to_respawn(harness.client_app(0)));

    harness.run(250);
    EXPECT_EQ(hit_points(harness.server_app()), 100);
    EXPECT_EQ(hit_points(harness.client_app(0)), 100);
    EXPECT_FALSE(counting_down_to_respawn(harness.client_app(0)));
}

}  // namespace
}  // namespace retreat::modules_health
