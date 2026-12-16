// Hidden doors over the network (new in C++; the Rust build checked them in the crawler testbed): a door opened by one
// player's channel is open (and passable) for everyone alike under latency, jitter and loss, a disconnect in the middle
// of a channel leaves one consistent door, and a dungeon reset closes it for everyone. A real server and two clients
// joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "harness.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::modules_hidden_doors {
namespace {

namespace api = engine_api;

void door_game(api::App& app) {
    app.insert_resource(testing::config());
    app.insert_resource(api::SimulationRng::from_seed(5));
    install_hidden_doors(app);
    api::World& world = app.world();
    world.insert_resource(
        gameplay_api::MapAreas{.areas = {testing::make_area("city", true, {-140.0F, -40.0F}, {-60.0F, 40.0F}),
                                         testing::make_area("dungeon", false, {-40.0F, -40.0F}, {40.0F, 40.0F})}});
    const api::Entity piece = world.spawn_named(piece_entity_name("secret_wall")).value();
    world.add<api::PhysicsBody>(piece, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                        .shape = api::PhysicsShape::cuboid(testing::wall_half)});
    world.add<api::Transform>(piece, api::Transform{.translation = testing::wall_at});
}

engine_netcore::HarnessConfig link(float loss) {
    engine_netcore::HarnessConfig made;
    made.margin_ticks = 4;
    made.seed = 11;
    made.up = {.latency_ticks = 4, .jitter_ticks = 1, .loss = loss};
    made.down = made.up;
    made.allowed_commands = {"door.use"};
    return made;
}

bool open_on(api::App& app) {
    const auto found = app.world().find_by_name(door_entity_name("secret_wall"));
    const auto* state = found ? app.world().try_get<const HiddenDoorState>(*found) : nullptr;
    return state != nullptr && state->open;
}

bool passable_on(api::App& app) {
    const auto piece = app.world().find_by_name(piece_entity_name("secret_wall"));
    return piece && app.world().has<api::Intangible>(*piece);
}

class DoorNetwork : public ::testing::TestWithParam<float> {
protected:
    engine_netcore::NetHarness harness{link(GetParam()), 2, &door_game};
    api::Entity body{};

    void SetUp() override {
        ASSERT_TRUE(harness.run_until_joined(600));
        api::World& world = server();
        const std::uint32_t id = harness.client(0).id();
        body = world.spawn_named(gameplay_api::player_entity_name({.value = id})).value();
        world.add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
        world.add<gameplay_api::LookAngles>(body);
        const auto center = world.resource<gameplay_api::CharacterSize>().center(testing::near_wall);
        world.add<api::Transform>(body, api::Transform{.translation = center});
        world.add<api::NetPose>(body, api::NetPose{.translation = center});
        harness.run(200);
    }
    api::World& server() {
        return harness.server_app().world();
    }
    void expect_everywhere(bool open) {
        EXPECT_EQ(open_on(harness.server_app()), open);
        EXPECT_EQ(passable_on(harness.server_app()), open);
        EXPECT_EQ(open_on(harness.client_app(0)), open);
        EXPECT_EQ(passable_on(harness.client_app(0)), open);
        EXPECT_EQ(open_on(harness.client_app(1)), open);
        EXPECT_EQ(passable_on(harness.client_app(1)), open);
    }
};

TEST_P(DoorNetwork, ADoorOpensAndClosesForEveryoneAlike) {
    expect_everywhere(false);
    harness.client(0).queue_input("door.use");
    harness.run(40);
    EXPECT_TRUE(server().has<gameplay_api::Channel>(body));
    expect_everywhere(false);
    harness.run(150);
    expect_everywhere(true);
    gameplay_api::write_message(server(), gameplay_api::DungeonReset{.area = {"dungeon"}});
    harness.run(60);
    expect_everywhere(false);
}

TEST_P(DoorNetwork, ADisconnectInTheMiddleOfTheChannelLeavesOneDoorForEveryone) {
    harness.client(0).queue_input("door.use");
    harness.run(40);
    ASSERT_TRUE(server().has<gameplay_api::Channel>(body));
    harness.client(0).close(harness.client_app(0).world());
    // What `player_spawn` does when a player leaves a safe area: the body goes at once.
    server().add<api::RemoveNetEntity>(body);
    harness.run(200);
    EXPECT_FALSE(open_on(harness.server_app()));
    EXPECT_FALSE(open_on(harness.client_app(1)));
    EXPECT_FALSE(passable_on(harness.client_app(1)));
}

INSTANTIATE_TEST_SUITE_P(Links, DoorNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_hidden_doors
