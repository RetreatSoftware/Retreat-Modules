// Areas over the network (new in C++; the Rust build checked it in the crawler testbed): a client receives only what
// is in its character's area, and follows its character when it changes area, under latency, jitter and loss. A real
// server and two clients joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "harness.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/health.hpp"

namespace retreat::modules_areas {
namespace {

namespace api = engine_api;
using gameplay_api::Vec3;

void areas_game(api::App& app) {
    install_areas(app);
    app.world().insert_resource(testing::two_areas());
    app.world().resource<gameplay_api::SpawnPoints>().points = {{.feet = {0.0F, 0.0F, 5.0F}, .yaw = 0.0F},
                                                                {.feet = {100.0F, 0.0F, 0.0F}, .yaw = 1.0F}};
}

// A named thing with a pose in the world (loot, a portal): interest gives it the zone of the area it stands in.
void place_thing(api::World& world, const std::string& name, Vec3 at) {
    const api::Entity entity = world.spawn_named(name).value_or(api::Entity{});
    world.add<api::Transform>(entity, api::Transform{.translation = at});
    world.add<api::NetPose>(entity, api::NetPose{.translation = at});
}

api::Entity place_character(api::World& world, std::uint32_t id, Vec3 feet) {
    const gameplay_api::CharacterSize size;
    const api::Entity entity =
        world.spawn_named(gameplay_api::player_entity_name({.value = id})).value_or(api::Entity{});
    world.add<gameplay_api::PlayerId>(entity, gameplay_api::PlayerId{.value = id});
    world.add<gameplay_api::LookAngles>(entity);
    world.add<api::Transform>(entity, api::Transform{.translation = size.center(feet)});
    world.add<api::NetPose>(entity, api::NetPose{.translation = size.center(feet)});
    return entity;
}

[[nodiscard]] bool sees(api::App& app, const std::string& name) {
    return app.world().find_by_name(name).has_value();
}

[[nodiscard]] std::string area_on_client(api::App& app, std::uint32_t id) {
    const auto entity = app.world().find_by_name(gameplay_api::player_entity_name({.value = id}));
    if (!entity) {
        return "(not seen)";
    }
    const auto* in_area = app.world().try_get<const gameplay_api::InArea>(*entity);
    return in_area == nullptr ? "(no area)" : in_area->area.value;
}

struct Session {
    engine_netcore::NetHarness harness;
    std::uint32_t a = 0;
    std::uint32_t b = 0;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        // A short link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
        // seconds.
        made.margin_ticks = 2;
        made.seed = 5;
        made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        return made;
    }

    explicit Session(float loss) : harness(config(loss), 2, &areas_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        a = harness.client(0).id();
        b = harness.client(1).id();
        api::World& world = harness.server_app().world();
        place_character(world, a, {2.0F, 0.0F, 2.0F});
        place_character(world, b, {100.0F, 0.0F, 3.0F});
        place_thing(world, "city_loot", {1.0F, 0.0F, 1.0F});
        place_thing(world, "cave_loot", {101.0F, 0.0F, 1.0F});
        EXPECT_TRUE(until([&] {
            return sees(harness.client_app(0), "city_loot") && sees(harness.client_app(1), "cave_loot");
        })) << "the clients never saw their areas";
    }

    // Runs on until `done`, at most 120 ticks (a wait that ends by the state, not by a guess of how long it takes).
    template <class Done>
    [[nodiscard]] bool until(const Done& done) {
        for (int i = 0; i < 120 && !done(); ++i) {
            harness.step();
        }
        return done();
    }

    // Runs a line on the server and then does what the physics step does with a teleport (this game has no physics).
    [[nodiscard]] std::string run_on_server(const std::string& line) {
        api::World& world = harness.server_app().world();
        const auto result = api::run_command_line(world, line);
        world.for_each_unordered<api::PhysicsTeleport>([&](api::Entity entity, api::PhysicsTeleport& teleport) {
            world.get<api::Transform>(entity).translation = teleport.position;
            world.get<api::NetPose>(entity).translation = teleport.position;
        });
        for (const auto entity : world.holders_of<api::PhysicsTeleport>()) {
            world.remove<api::PhysicsTeleport>(entity);
        }
        return result ? std::string{} : result.error().message;
    }
};

class AreasNetwork : public ::testing::TestWithParam<float> {};

TEST_P(AreasNetwork, EachClientSeesOnlyTheCharactersAndThingsOfItsOwnArea) {
    Session session(GetParam());
    auto& city_client = session.harness.client_app(0);
    auto& cave_client = session.harness.client_app(1);
    EXPECT_TRUE(sees(city_client, "city_loot"));
    EXPECT_FALSE(sees(city_client, "cave_loot"));
    EXPECT_FALSE(sees(city_client, gameplay_api::player_entity_name({.value = session.b})));
    EXPECT_TRUE(sees(cave_client, "cave_loot"));
    EXPECT_FALSE(sees(cave_client, "city_loot"));
    EXPECT_FALSE(sees(cave_client, gameplay_api::player_entity_name({.value = session.a})));
    EXPECT_EQ(area_on_client(city_client, session.a), "city");
    EXPECT_EQ(area_on_client(cave_client, session.b), "cave");
}

TEST_P(AreasNetwork, ACharacterThatChangesAreaSeesTheNewAreaAndNoLongerTheOld) {
    Session session(GetParam());
    ASSERT_EQ(session.run_on_server("areas.move " + std::to_string(session.a) + " cave"), "");
    auto& moved = session.harness.client_app(0);
    auto& stayed = session.harness.client_app(1);
    const std::string player_a = gameplay_api::player_entity_name({.value = session.a});
    const std::string player_b = gameplay_api::player_entity_name({.value = session.b});
    // The move is over when the mover sees the new area and the other client sees the mover (the last to arrive).
    EXPECT_TRUE(
        session.until([&] { return sees(moved, "cave_loot") && sees(stayed, player_a) && sees(moved, player_b); }));
    EXPECT_TRUE(session.until([&] { return !sees(moved, "city_loot") && !sees(stayed, "city_loot"); }));
    EXPECT_EQ(area_on_client(moved, session.a), "cave");
    EXPECT_TRUE(sees(moved, "cave_loot"));
    EXPECT_FALSE(sees(moved, "city_loot")) << "the old area is no longer sent";
    EXPECT_TRUE(sees(moved, gameplay_api::player_entity_name({.value = session.b}))) << "the other player is there now";
    EXPECT_TRUE(sees(stayed, gameplay_api::player_entity_name({.value = session.a})));
    EXPECT_FALSE(sees(stayed, "city_loot"));
    // And back again.
    ASSERT_EQ(session.run_on_server("areas.move " + std::to_string(session.a) + " city"), "");
    EXPECT_TRUE(session.until([&] { return sees(moved, "city_loot") && !sees(stayed, player_a); }));
    EXPECT_TRUE(session.until([&] { return !sees(moved, "cave_loot"); }));
    EXPECT_EQ(area_on_client(moved, session.a), "city");
    EXPECT_TRUE(sees(moved, "city_loot"));
    EXPECT_FALSE(sees(moved, "cave_loot"));
    EXPECT_FALSE(sees(stayed, gameplay_api::player_entity_name({.value = session.a})));
}

INSTANTIATE_TEST_SUITE_P(Links, AreasNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_areas
