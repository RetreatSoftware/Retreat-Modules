// Parties over the network with latency, jitter and loss (new in C++; the Rust build checked them in the
// Dungeon-Crawler testbed): invite, accept, leave and disconnect. A real server and clients joined by the engine's
// in-process network (NetHarness). The bodies are made by the test, as the account and spawn modules would.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_party/module.hpp"

namespace retreat::modules_party {
namespace {

void party_game(engine_api::App& app) {
    engine_api::add_ui_grid_contract(app);
    install_party(app);
}

[[nodiscard]] std::string run_line(engine_api::App& app, const std::string& line) {
    const auto result = engine_api::run_command_line(app.world(), line);
    return result ? std::string{} : result.error().message;
}

[[nodiscard]] bool until(engine_netcore::NetHarness& harness, engine_api::App& app, const std::string& line) {
    for (int tick = 0; tick < 900; ++tick) {
        if (run_line(app, line).empty()) {
            return true;
        }
        harness.step();
    }
    return false;
}

engine_api::Entity add_body(engine_api::App& server, std::uint32_t player, const std::string& name,
                            const std::string& lower) {
    engine_api::World& world = server.world();
    const auto body = world.spawn_named("character_" + lower + "-1_1").value_or(engine_api::Entity{});
    world.add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = player});
    world.add<gameplay_api::PlayingCharacter>(
        body, gameplay_api::PlayingCharacter{.id = {.value = lower + "-1"}, .name = name, .account = {.value = lower}});
    world.add<engine_api::Transform>(body);
    return body;
}

TEST(PartyNetwork, InviteAcceptLeaveAndDisconnectReachExactlyTheirPlayers) {
    engine_netcore::HarnessConfig config;
    // A short lossy link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
    // seconds.
    config.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = 0.05F};
    config.down = config.up;
    config.margin_ticks = 2;
    engine_netcore::NetHarness harness(config, 3, &party_game);
    ASSERT_TRUE(harness.run_until_joined(300));
    engine_api::App& server = harness.server_app();
    engine_api::App& ada = harness.client_app(0);
    engine_api::App& bob = harness.client_app(1);
    engine_api::App& cid = harness.client_app(2);
    add_body(server, harness.client(0).id(), "Ada", "ada");
    const auto bob_body = add_body(server, harness.client(1).id(), "Bob", "bob");
    add_body(server, harness.client(2).id(), "Cid", "cid");
    // The clients need their own bodies to find their views; the harness sends the server's to them.
    ASSERT_TRUE(until(harness, ada, "assert.party_members nobody"));
    ASSERT_TRUE(until(harness, bob, "assert.party_members nobody"));
    ASSERT_TRUE(until(harness, cid, "assert.party_members nobody"));
    ASSERT_EQ(run_line(ada, "party.invite Bob"), "");
    ASSERT_TRUE(until(harness, bob, "assert.party_invited Ada"));
    EXPECT_EQ(run_line(cid, "assert.party_invited nobody"), "");
    ASSERT_EQ(run_line(bob, "party.accept"), "");
    ASSERT_TRUE(until(harness, ada, "assert.party_members Ada Bob"));
    ASSERT_TRUE(until(harness, bob, "assert.party_members Ada Bob"));
    EXPECT_EQ(run_line(cid, "assert.party_members nobody"), "");
    ASSERT_EQ(run_line(bob, "party.leave"), "");
    ASSERT_TRUE(until(harness, ada, "assert.party_members nobody"));
    // A disconnect: the player's body goes (the spawn module's work), and with it the membership.
    ASSERT_EQ(run_line(ada, "party.invite Bob"), "");
    ASSERT_TRUE(until(harness, bob, "assert.party_invited Ada"));
    ASSERT_EQ(run_line(bob, "party.accept"), "");
    ASSERT_TRUE(until(harness, ada, "assert.party_members Ada Bob"));
    harness.client(1).close(bob.world());
    harness.run(6);  // the close reaches the server
    server.world().despawn(bob_body);
    EXPECT_TRUE(until(harness, ada, "assert.party_members nobody"));
}

}  // namespace
}  // namespace retreat::modules_party
