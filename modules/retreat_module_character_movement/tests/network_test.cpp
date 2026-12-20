// Predicted movement over the network (new in C++; the Rust build checked it in Retreat-Arena): a client moves its
// own character before the server answers, and ends where the server says, with latency, jitter and loss. A real
// server and client with real physics, joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <cmath>

#include <cmath>
#include <cstdint>
#include <string>

#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_character_movement/module.hpp"

namespace retreat::modules_character_movement {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

void movement_game(api::App& app) {
    api::World& world = app.world();
    const api::Entity ground = world.spawn_named("ground").value_or(api::Entity{});
    world.add<api::Transform>(ground, api::Transform{.translation = {0.0F, -0.5F, 0.0F}});
    world.add<api::PhysicsBody>(ground, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                         .shape = api::PhysicsShape::cuboid({100.0F, 0.5F, 100.0F})});
    install_character_movement(app);
}

[[nodiscard]] Vec3 position(api::App& app, const std::string& name) {
    const auto entity = app.world().find_by_name(name);
    return entity ? app.world().get<const api::Transform>(*entity).translation : Vec3{0.0F, -1000.0F, 0.0F};
}

struct Session {
    engine_netcore::NetHarness harness;
    std::string name;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        // A short link (3 ticks, one of jitter: lines still swap places, the client is still ahead of the server by a
        // latency): a test takes 0.1 s, so it cannot simulate seconds.
        made.margin_ticks = 2;
        made.seed = 7;
        made.up = {.latency_ticks = 3, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"movement.input"};
        return made;
    }
    explicit Session(float loss) : harness(config(loss), 1, &movement_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        const PlayerId player{.value = harness.client(0).id()};
        name = gameplay_api::player_entity_name(player);
        api::World& world = harness.server_app().world();
        const gameplay_api::CharacterSize size{};
        const api::Entity entity = world.spawn_named(name).value_or(api::Entity{});
        world.add<PlayerId>(entity, player);
        world.add<api::Transform>(entity, api::Transform{.translation = {0.0F, size.height / 2.0F, 0.0F}});
        world.add<api::PhysicsBody>(entity, api::PhysicsBody::character(size.capsule_half_height(), size.radius));
        for (int waited = 0; waited < 120 && on_client().y == 0.0F; ++waited) {
            harness.step();
        }
    }
    // Holds (or lets go of) the forward key on the client.
    void forward(float value) {
        auto& analog = harness.client_app(0).world().resource<api::AnalogInput>();
        EXPECT_TRUE(analog.force_axis(advance_axis, value).has_value());
        // The engine's input library applies it each frame; a module's test may not link it.
        analog.update([](const std::string&) { return false; });
    }
    [[nodiscard]] Vec3 on_server() {
        return position(harness.server_app(), name);
    }
    [[nodiscard]] Vec3 on_client() {
        return position(harness.client_app(0), name);
    }
};

void expect_prediction_converges(float loss) {
    Session session(loss);
    const Vec3 start = session.on_client();
    EXPECT_NEAR(start.z, 0.0F, 0.05F) << "the character is replicated and stands";
    session.forward(1.0F);
    session.harness.run(10);
    for (int waited = 0; waited < 60 && session.on_client().z > -0.5F; ++waited) {
        session.harness.step();
    }
    // Predicted: the client is ahead of the server, which has the input only a latency later. Forward is -Z.
    EXPECT_LT(session.on_client().z, -0.5F);
    EXPECT_LT(session.on_client().z, session.on_server().z - 0.2F);
    // Walk on until the server is more than 5 m on (not a fixed number of ticks), at most 200.
    for (int waited = 0; waited < 200 && session.on_server().z > -5.0F; ++waited) {
        session.harness.step();
    }
    session.forward(0.0F);
    // Until the client has settled where the server has it (the prediction has converged), at most 120 ticks.
    for (int waited = 0; waited < 120 && std::abs(session.on_client().z - session.on_server().z) > 0.01F; ++waited) {
        session.harness.step();
    }
    session.harness.run(6);  // and stays there
    const Vec3 server = session.on_server();
    const Vec3 client = session.on_client();
    EXPECT_LT(server.z, -5.0F);
    EXPECT_NEAR(client.x, server.x, 0.01F);
    EXPECT_NEAR(client.y, server.y, 0.01F);
    EXPECT_NEAR(client.z, server.z, 0.01F);
    EXPECT_EQ(session.harness.client(0).stats().refused_rollbacks, 0U);
}

TEST(MovementNetwork, ThePredictionAgreesWithTheServerUnderLatency) {
    expect_prediction_converges(0.0F);
}

TEST(MovementNetwork, ThePredictionConvergesUnderLatencyAndLoss) {
    expect_prediction_converges(0.08F);
}

}  // namespace
}  // namespace retreat::modules_character_movement
