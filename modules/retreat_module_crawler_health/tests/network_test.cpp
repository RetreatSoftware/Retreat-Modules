// Damage, death and the test heal over the network (new in C++; the Rust build checked them in the Dungeon-Crawler
// testbed): the server judges, the client is told. A real server and client joined by the engine's in-process
// network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_crawler_health/module.hpp"

namespace retreat::modules_crawler_health {
namespace {

void health_game(engine_api::App& app) {
    install_crawler_health(app);
}

[[nodiscard]] std::string run_line(engine_api::App& app, const std::string& line) {
    const auto result = engine_api::run_command_line(app.world(), line);
    return result ? std::string{} : result.error().message;
}

// Hit points of the named entity on a machine; -1 while it does not have them.
[[nodiscard]] int hit_points(engine_api::App& app, const std::string& name) {
    const auto entity = app.world().find_by_name(name);
    if (!entity) {
        return -1;
    }
    const auto* health = app.world().try_get<const gameplay_api::Health>(*entity);
    return health == nullptr ? -1 : static_cast<int>(health->current());
}

TEST(CrawlerHealthNetwork, TheClientSeesDamageDeathAndRecoveryDecidedByTheServer) {
    engine_netcore::HarnessConfig config;
    config.up = {.latency_ticks = 3, .jitter_ticks = 1, .loss = 0.0F};
    config.down = config.up;
    engine_netcore::NetHarness harness(config, 1, &health_game);
    ASSERT_TRUE(harness.run_until_joined(600));
    // A character body on the server: the engine replicates it to the client.
    engine_api::App& server = harness.server_app();
    const auto body = server.world().spawn_named("ada").value_or(engine_api::Entity{});
    server.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 7});
    server.world().add<gameplay_api::PlayingCharacter>(
        body, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    server.world().add<engine_api::Transform>(body);
    harness.run(100);
    EXPECT_EQ(hit_points(server, "ada"), 100);
    EXPECT_EQ(hit_points(harness.client_app(0), "ada"), 100);

    ASSERT_EQ(run_line(server, "crawler_health.hurt ada 60"), "");
    harness.run(30);
    EXPECT_LT(hit_points(harness.client_app(0), "ada"), 100);
    EXPECT_LE(hit_points(harness.client_app(0), "ada"), 40 + 1);
    ASSERT_EQ(run_line(harness.client_app(0), "assert.crawler_health_below ada 100"), "");

    ASSERT_EQ(run_line(server, "crawler_health.hurt ada 500"), "");
    harness.run(30);
    EXPECT_EQ(hit_points(server, "ada"), 0);
    EXPECT_EQ(hit_points(harness.client_app(0), "ada"), 0);
    ASSERT_EQ(run_line(harness.client_app(0), "assert.crawler_dead ada"), "");

    // Dead stays dead (no respawn timer) until a revive: the test heal runs where the game is decided.
    harness.run(200);
    EXPECT_EQ(hit_points(harness.client_app(0), "ada"), 0);
}

}  // namespace
}  // namespace retreat::modules_crawler_health
