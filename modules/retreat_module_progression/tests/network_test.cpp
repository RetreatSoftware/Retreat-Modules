// Experience and the class over the network (new in C++; the Rust build checked them in the Dungeon-Crawler testbed):
// the server awards and saves, the client sees level, experience and stats. A real server and client joined by the
// engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_module_progression/module.hpp"

namespace retreat::modules_progression {
namespace {

void progression_game(engine_api::App& app) {
    app.insert_resource(gameplay_api::ClassCatalog{
        .choose_at_level = 10,
        .classes = {gameplay_api::ClassDef{.id = "warrior", .name = "Warrior", .per_level = gameplay_api::Stats(1, 0, 0, 1)}}});
    app.insert_resource(engine_store::RecordStore::in_memory());
    install_progression(app);
}

[[nodiscard]] std::string run_line(engine_api::App& app, const std::string& line) {
    const auto result = engine_api::run_command_line(app.world(), line);
    return result ? std::string{} : result.error().message;
}

TEST(ProgressionNetwork, TheClientSeesExperienceAndLevelsAwardedByTheServer) {
    engine_netcore::HarnessConfig config;
    config.up = {.latency_ticks = 3, .jitter_ticks = 1, .loss = 0.0F};
    config.down = config.up;
    engine_netcore::NetHarness harness(config, 1, &progression_game);
    ASSERT_TRUE(harness.run_until_joined(600));
    engine_api::App& server = harness.server_app();
    const auto body = server.world().spawn_named("ada").value_or(engine_api::Entity{});
    server.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 7});
    server.world().add<gameplay_api::PlayingCharacter>(
        body, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    server.world().add<engine_api::Transform>(body);
    harness.run(100);
    ASSERT_EQ(run_line(server, "assert.progress ada 1 0"), "");
    ASSERT_EQ(run_line(harness.client_app(0), "assert.progress ada 1 0"), "");

    // 40 for level 2 and 60 for level 3, and 5 over.
    gameplay_api::write_message(server.world(),
                                gameplay_api::XpAwarded{.body = body, .amount = 105, .source = gameplay_api::XpSource::Monster});
    harness.run(40);
    ASSERT_EQ(run_line(server, "assert.progress ada 3 5"), "");
    EXPECT_EQ(run_line(harness.client_app(0), "assert.progress ada 3 5"), "");
    EXPECT_EQ(run_line(harness.client_app(0), "assert.stats ada 7 7 7 7"), "");
}

}  // namespace
}  // namespace retreat::modules_progression
