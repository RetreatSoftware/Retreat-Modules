// Gates over the network (new in C++; the Rust build checked them in the crawler testbed): a gate opened, cleared and
// closed where the game is decided looks the same to every client under latency, jitter and loss, and closing still
// sends a player who disconnected in the dungeon to the city. A real server and two clients joined by the engine's
// in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "harness.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::modules_gates {
namespace {

namespace api = engine_api;

void gate_game(api::App& app) {
    auto config = testing::test_config();
    config.spawn_every_seconds = 1000.0F;
    config.lifetime_seconds = 60.0F;
    // A short wait between the clear and the closing: a test takes 0.1 s (the rule is the same at any length).
    config.close_after_clear_seconds = 0.3F;
    app.insert_resource(config);
    app.insert_resource(api::SimulationRng::from_seed(7));
    install_gates(app);
    testing::insert_map(app.world());
}

engine_netcore::HarnessConfig link(float loss) {
    engine_netcore::HarnessConfig made;
    // A short link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate seconds.
    made.margin_ticks = 2;
    made.seed = 11;
    made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
    made.down = made.up;
    return made;
}

struct Look {
    std::string dungeon;
    std::string rank;
    bool cleared = false;
    [[nodiscard]] bool operator==(const Look&) const = default;
};

std::vector<Look> gates_on(api::App& app) {
    std::vector<Look> found;
    app.world().for_each_named_in_name_order<const gameplay_api::EntryGate>(
        [&](api::Entity entity, const gameplay_api::EntryGate& gate) {
            if (!app.world().has<api::RetiredEntity>(entity) && !app.world().has<api::RemoveNetEntity>(entity)) {
                found.push_back({.dungeon = gate.dungeon.value,
                                 .rank = std::string(gameplay_api::gate_rank_letter(gate.shown_rank)),
                                 .cleared = gate.cleared});
            }
        });
    return found;
}

class GateNetwork : public ::testing::TestWithParam<float> {};

TEST_P(GateNetwork, AGateOpensClearsAndClosesForEveryoneAlike) {
    engine_netcore::NetHarness harness(link(GetParam()), 2, &gate_game);
    ASSERT_TRUE(harness.run_until_joined(300));
    api::World& server = harness.server_app().world();
    // Runs on until `done`, at most 120 ticks (a wait that ends by the state, not by a guess of how long it takes).
    const auto until = [&](const auto& done) {
        for (int i = 0; i < 120 && !done(); ++i) {
            harness.step();
        }
        return done();
    };
    const std::vector<Look> open{{.dungeon = "dungeon_e", .rank = "E", .cleared = false}};
    ASSERT_TRUE(
        until([&] { return gates_on(harness.client_app(0)) == open && gates_on(harness.client_app(1)) == open; }));
    ASSERT_EQ(gates_on(harness.server_app()), open);
    EXPECT_EQ(gates_on(harness.client_app(0)), open);
    EXPECT_EQ(gates_on(harness.client_app(1)), open);
    // A client cannot open or close gates.
    EXPECT_FALSE(api::run_command_line(harness.client_app(0).world(), "gates.close dungeon_e").has_value());

    // A second gate, and the first one's boss dies.
    ASSERT_TRUE(api::run_command_line(server, "gates.open dungeon_d south C").has_value());
    ASSERT_TRUE(api::run_command_line(server, "gates.close dungeon_d").has_value());
    harness.run(12);  // longer than the opening and closing take to reach a client, which must never see the gate
    EXPECT_EQ(gates_on(harness.client_app(0)), open) << "opened and closed at once: nothing is left";

    // A player in the dungeon who disconnects: the body is still there when the gate closes.
    const std::uint32_t id = harness.client(1).id();
    const api::Entity body = server.spawn_named(gameplay_api::player_entity_name({.value = id})).value();
    server.add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
    server.add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {"dungeon_e"}});
    server.add<gameplay_api::LookAngles>(body);
    server.add<api::Transform>(body, api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
    server.add<api::NetPose>(body, api::NetPose{.translation = {500.0F, 0.9F, 0.0F}});
    harness.run(6);
    harness.client(1).close(harness.client_app(1).world());

    gameplay_api::write_message(server,
                                gameplay_api::BossDefeated{.area = {"dungeon_e"}, .feet = {520.0F, 0.0F, 5.0F}});
    const std::vector<Look> cleared{{.dungeon = "dungeon_e", .rank = "E", .cleared = true}};
    ASSERT_TRUE(until([&] { return gates_on(harness.client_app(0)) == cleared; }));
    EXPECT_EQ(gates_on(harness.server_app()), cleared);

    // The gate closes close_after_clear_seconds after the clear.
    ASSERT_TRUE(
        until([&] { return gates_on(harness.client_app(0)).empty() && gates_on(harness.server_app()).empty(); }));
    EXPECT_EQ(server.get<gameplay_api::InArea>(body).area.value, "city");
    EXPECT_TRUE(server.has<api::PhysicsTeleport>(body) || server.get<api::Transform>(body).translation.x == 0.0F);
}

INSTANTIATE_TEST_SUITE_P(Links, GateNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_gates
