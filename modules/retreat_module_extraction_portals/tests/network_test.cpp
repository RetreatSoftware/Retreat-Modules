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

// A short channel: a test takes 0.1 s, so it cannot run the 4 s channel of the defaults (the rules are the same at any
// length).
ExtractionPortalsConfig short_channel() {
    auto config = testing::quick(0);
    config.channel_seconds = 0.3F;
    return config;
}

void extraction_game(api::App& app) {
    app.insert_resource(short_channel());
    install_extraction_portals(app);
    testing::insert_map(app.world());
}

// The same game with a portal that lives 0.5 s (32 ticks), to watch one end by its own lifetime.
void short_lived_game(api::App& app) {
    auto config = short_channel();
    config.lifetime_seconds = 0.5F;
    app.insert_resource(config);
    install_extraction_portals(app);
    testing::insert_map(app.world());
}

struct Session {
    engine_netcore::NetHarness harness;
    std::uint32_t id = 0;
    // How many teleports the server's physics step would have run for the body: the proof of a trip that cannot be
    // read from the body afterwards, because `run` removes each teleport the way the physics step does.
    std::uint32_t teleports_seen = 0;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        made.margin_ticks = 2;
        made.seed = 11;
        made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"extraction.use"};
        return made;
    }

    explicit Session(float loss, engine_netcore::HarnessGame game = &extraction_game) : harness(config(loss), 1, game) {
        EXPECT_TRUE(harness.run_until_joined(300));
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
        EXPECT_TRUE(run_until([&] {
            return area_on(harness.client_app(0)) == "dungeon" && portals_on(harness.client_app(0)) == 1U;
        })) << "the body and the portal never reached the client";
    }

    // Runs on until `done`, at most `limit` ticks (a wait that ends by the state, not by a guess of how long it takes).
    template <class Done>
    [[nodiscard]] bool run_until(Done done, int limit = 120) {
        for (int i = 0; i < limit && !done(); ++i) {
            run(1);
        }
        return done();
    }

    // Runs `ticks` ticks; after each, does what the physics step does with a teleport (this game has no physics).
    void run(int ticks) {
        for (int i = 0; i < ticks; ++i) {
            harness.step();
            api::World& world = harness.server_app().world();
            world.for_each_unordered<api::PhysicsTeleport>([&](api::Entity entity, api::PhysicsTeleport& teleport) {
                ++teleports_seen;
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
    [[nodiscard]] std::string notice_on(api::App& app) {
        const auto* notice = app.world().try_get<const gameplay_api::ChannelNotice>(body_on(app));
        return notice == nullptr ? std::string{} : notice->text;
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
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); })) << "the server's channel runs";
    EXPECT_EQ(session.area_on(server), "dungeon") << "nothing before the channel completes";
    EXPECT_TRUE(session.run_until([&] { return session.extractions_on(client) == 1U; }));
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
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    ASSERT_EQ(api::run_command_line(server.world(), "extraction.open_only west").has_value(), true);
    session.run(40);  // longer than the channel: a trip that was not cancelled would have happened by now
    EXPECT_EQ(session.teleports_seen, 0U);
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_FALSE(session.channeling_on(client));
    EXPECT_EQ(session.area_on(server), "dungeon");
    EXPECT_EQ(session.area_on(client), "dungeon");
    EXPECT_EQ(session.extractions_on(server), 0U);
}

TEST_P(ExtractionNetwork, ADisconnectInTheMiddleOfAChannelDoesNotStopIt) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    session.harness.client(0).queue_input("extraction.use");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    session.harness.client(0).close(session.harness.client_app(0).world());
    ASSERT_TRUE(session.run_until([&] { return session.extractions_on(server) == 1U; }));
    session.run(10);  // a second trip, if there were one, would show now
    // As in Rust, the channel belongs to the body, not to the connection: this game has no module that removes a
    // leaver's body (`player_spawn` does that in a game), so the trip completes, once.
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_EQ(session.area_on(server), "city");
    EXPECT_EQ(session.extractions_on(server), 1U);
    EXPECT_EQ(session.teleports_seen, 1U);
}

TEST_P(ExtractionNetwork, PressingAgainInTheMiddleCancelsOnBothMachinesWithNoTrip) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    session.harness.client(0).queue_input("extraction.use");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    session.harness.client(0).queue_input("extraction.use");
    EXPECT_TRUE(session.run_until([&] { return session.notice_on(client) == "Cancelled"; }));
    session.run(30);  // longer than the channel: a trip that was not cancelled would have happened by now
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_FALSE(session.channeling_on(client));
    EXPECT_EQ(session.notice_on(server), "Cancelled");
    EXPECT_EQ(session.notice_on(client), "Cancelled") << "the client is told why";
    EXPECT_EQ(session.area_on(server), "dungeon");
    EXPECT_EQ(session.teleports_seen, 0U);
    EXPECT_EQ(session.extractions_on(server), 0U);
}

TEST_P(ExtractionNetwork, APortalThatReachesTheEndOfItsLifetimeIsGoneOnBothMachines) {
    Session session(GetParam(), &short_lived_game);
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    ASSERT_EQ(session.portals_on(server), 1U);
    ASSERT_EQ(session.portals_on(client), 1U);
    EXPECT_TRUE(session.run_until([&] { return session.portals_on(server) == 0U; }, 200)) << "the server ends it";
    EXPECT_TRUE(session.run_until([&] { return session.portals_on(client) == 0U; }))
        << "and the client no longer sees it";
}

TEST_P(ExtractionNetwork, ABodyRemovedInTheMiddleOfAChannelMakesNoTrip) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    session.harness.client(0).queue_input("extraction.use");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    // What `player_spawn` does when a player leaves a safe area: the body goes at once.
    const auto body = session.body_on(server);
    server.world().add<api::RemoveNetEntity>(body);
    session.run(40);  // longer than the channel
    EXPECT_EQ(session.portals_on(server), 1U) << "the portal is untouched";
    EXPECT_EQ(session.teleports_seen, 0U) << "no teleport was ever requested for the removed body";
}

INSTANTIATE_TEST_SUITE_P(Links, ExtractionNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_extraction_portals
