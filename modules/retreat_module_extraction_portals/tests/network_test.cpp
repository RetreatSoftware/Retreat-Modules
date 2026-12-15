// Extraction portals over the network (new in C++; the Rust build checked it in the crawler testbed): a portal opened
// where the game is decided is seen by a client, extracting agrees between the server and the client under latency,
// jitter and loss, a portal that closes in the middle cancels the channel on both, and a player that disconnects (or
// whose body is removed) in the middle of one leaves nothing half done. A real server and a client joined by the
// engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "harness.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_netcore/harness.hpp"

namespace retreat::modules_extraction_portals {
namespace {

namespace api = engine_api;
using gameplay_api::Vec3;

void extraction_game(api::App& app) {
    app.insert_resource(testing::quick(0));
    install_extraction_portals(app);
    testing::insert_map(app.world());
}

struct Session {
    engine_netcore::NetHarness harness;
    std::uint32_t id = 0;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        made.margin_ticks = 4;
        made.seed = 11;
        made.up = {.latency_ticks = 4, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"extraction.use"};
        return made;
    }

    explicit Session(float loss) : harness(config(loss), 1, &extraction_game) {
        EXPECT_TRUE(harness.run_until_joined(600));
        id = harness.client(0).id();
        api::World& world = harness.server_app().world();
        const gameplay_api::CharacterSize size;
        const Vec3 feet{499.0F, 0.0F, 0.0F};
        const api::Entity body =
            world.spawn_named(gameplay_api::player_entity_name({.value = id})).value_or(api::Entity{});
        world.add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
        world.add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = {"ada-1"}, .name = "Ada", .account = {"ada"}});
        world.add<gameplay_api::LookAngles>(body);
        world.add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {"dungeon"}});
        world.add<api::Transform>(body, api::Transform{.translation = size.center(feet)});
        world.add<api::NetPose>(body, api::NetPose{.translation = size.center(feet)});
        EXPECT_EQ(api::run_command_line(world, "extraction.open_now middle").has_value(), true);
        run(200);
    }

    // Runs `ticks` ticks; after each, does what the physics step does with a teleport (this game has no physics).
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            harness.step();
            api::World& world = harness.server_app().world();
            world.for_each_unordered<api::PhysicsTeleport>([&](api::Entity entity, api::PhysicsTeleport& teleport) {
                world.get<api::Transform>(entity).translation = teleport.position;
                world.get<api::NetPose>(entity).translation = teleport.position;
            });
            for (const auto entity : world.holders_of<api::PhysicsTeleport>()) {
                world.remove<api::PhysicsTeleport>(entity);
            }
        }
    }

    [[nodiscard]] api::Entity body_on(api::App& app) {
        return app.world().find_by_name(gameplay_api::player_entity_name({.value = id})).value_or(api::Entity{});
    }
    [[nodiscard]] std::string area_on(api::App& app) {
        const auto* in_area = app.world().try_get<const gameplay_api::InArea>(body_on(app));
        return in_area == nullptr ? "(none)" : in_area->area.value;
    }
    [[nodiscard]] std::uint32_t extractions_on(api::App& app) {
        const auto* extractions = app.world().try_get<const Extractions>(body_on(app));
        return extractions == nullptr ? 0 : extractions->count;
    }
    [[nodiscard]] bool channeling_on(api::App& app) {
        return app.world().has<gameplay_api::Channel>(body_on(app));
    }
    [[nodiscard]] std::size_t portals_on(api::App& app) {
        return open_portals(app.world()).size();
    }
};

class ExtractionNetwork : public ::testing::TestWithParam<float> {};

TEST_P(ExtractionNetwork, ExtractingAgreesBetweenTheServerAndTheClient) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    EXPECT_EQ(session.portals_on(server), 1U);
    EXPECT_EQ(session.portals_on(client), 1U) << "the portal reaches the client in its dungeon";
    EXPECT_EQ(session.area_on(client), "dungeon");
    session.harness.client(0).queue_input("extraction.use");
    session.run(60);
    EXPECT_TRUE(session.channeling_on(server)) << "the server's channel runs";
    EXPECT_EQ(session.area_on(server), "dungeon") << "nothing before the channel completes";
    session.run(300);
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_EQ(session.area_on(server), "city");
    EXPECT_EQ(session.area_on(client), "city");
    EXPECT_EQ(session.extractions_on(server), 1U);
    EXPECT_EQ(session.extractions_on(client), 1U);
    EXPECT_FALSE(session.channeling_on(client));
}

TEST_P(ExtractionNetwork, APortalThatClosesInTheMiddleCancelsTheChannelOnBothMachines) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    session.harness.client(0).queue_input("extraction.use");
    session.run(60);
    ASSERT_TRUE(session.channeling_on(server));
    ASSERT_EQ(api::run_command_line(server.world(), "extraction.open_only west").has_value(), true);
    session.run(300);
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_FALSE(session.channeling_on(client));
    EXPECT_EQ(session.area_on(server), "dungeon");
    EXPECT_EQ(session.area_on(client), "dungeon");
    EXPECT_EQ(session.extractions_on(server), 0U);
}

TEST_P(ExtractionNetwork, ADisconnectInTheMiddleOfAChannelLeavesTheServerConsistent) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    session.harness.client(0).queue_input("extraction.use");
    session.run(60);
    ASSERT_TRUE(session.channeling_on(server));
    session.harness.client(0).close(session.harness.client_app(0).world());
    session.run(300);
    // This game has no module that removes a leaver's body, so the body finishes its trip: whole or not at all, never a
    // channel that stays or a half trip.
    EXPECT_FALSE(session.channeling_on(server));
    const auto area = session.area_on(server);
    EXPECT_TRUE(area == "city" || area == "dungeon") << area;
    EXPECT_EQ(session.extractions_on(server), area == "city" ? 1U : 0U);
}

TEST_P(ExtractionNetwork, ABodyRemovedInTheMiddleOfAChannelMakesNoTrip) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    session.harness.client(0).queue_input("extraction.use");
    session.run(60);
    ASSERT_TRUE(session.channeling_on(server));
    // What `player_spawn` does when a player leaves a safe area: the body goes at once.
    const auto body = session.body_on(server);
    server.world().add<api::RemoveNetEntity>(body);
    session.run(300);
    EXPECT_EQ(session.portals_on(server), 1U) << "the portal is untouched";
    EXPECT_FALSE(server.world().has<api::PhysicsTeleport>(body));
}

INSTANTIATE_TEST_SUITE_P(Links, ExtractionNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_extraction_portals
