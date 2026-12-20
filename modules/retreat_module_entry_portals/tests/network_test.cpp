// Entry portals over the network (new in C++; the Rust build checked it in the crawler testbed): entering and leaving
// agree between the server and a client under latency, jitter and loss, a channel is the server's whatever the client
// sees, and a player that disconnects (or whose body is removed) in the middle of one leaves nothing half done.
// A real server and a client joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <string>

#include "harness.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_netcore/harness.hpp"

namespace retreat::modules_entry_portals {
namespace {

namespace api = engine_api;
using gameplay_api::Vec3;

void portals_game(api::App& app) {
    // Protection lasts longer than any test, so a protection that is gone after leaving was removed by the leave, not
    // run out.
    EntryPortalsConfig config;
    config.protection_seconds = 60.0F;
    // Short channels and way out: a test takes 0.1 s, so it cannot run the 2 s channels and the 5 s way out of the
    // defaults (the rules are the same at any length; the defaults are the module's own tests').
    config.enter_seconds = 0.3F;
    config.leave_seconds = 0.3F;
    config.way_out_seconds = 0.5F;
    app.insert_resource(config);
    install_entry_portals(app);
    testing::insert_map(app.world());
}

struct Session {
    engine_netcore::NetHarness harness;
    std::uint32_t id = 0;
    // How many teleports the server's physics step would have run: the trip itself, which cannot be read from the body
    // afterwards because `run` removes each teleport the way the physics step does.
    std::uint32_t teleports_seen = 0;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        made.margin_ticks = 2;
        made.seed = 7;
        made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"portal.enter", "portal.leave", "portal.interact"};
        return made;
    }

    explicit Session(float loss) : harness(config(loss), 1, &portals_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        id = harness.client(0).id();
        api::World& world = harness.server_app().world();
        const gameplay_api::CharacterSize size;
        const Vec3 feet{0.0F, 0.0F, -25.0F};
        const api::Entity body =
            world.spawn_named(gameplay_api::player_entity_name({.value = id})).value_or(api::Entity{});
        world.add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = id});
        world.add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = {"ada-1"}, .name = "Ada", .account = {"ada"}});
        world.add<gameplay_api::LookAngles>(body);
        world.add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {"city"}});
        world.add<api::Transform>(body, api::Transform{.translation = size.center(feet)});
        world.add<api::NetPose>(body, api::NetPose{.translation = size.center(feet)});
        EXPECT_TRUE(run_until([&] { return area_on(harness.client_app(0)) == "city"; }))
            << "the body never reached the client";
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
    [[nodiscard]] std::uint32_t trips_on(api::App& app) {
        const auto* trips = app.world().try_get<const PortalTrips>(body_on(app));
        return trips == nullptr ? 0 : trips->trips;
    }
    [[nodiscard]] bool channeling_on(api::App& app) {
        return app.world().has<gameplay_api::Channel>(body_on(app));
    }
    [[nodiscard]] std::string channel_notice_on(api::App& app) {
        const auto* notice = app.world().try_get<const gameplay_api::ChannelNotice>(body_on(app));
        return notice == nullptr ? std::string{} : notice->text;
    }
    [[nodiscard]] std::string portal_notice_on(api::App& app) {
        const auto* notice = app.world().try_get<const PortalNotice>(body_on(app));
        return notice == nullptr ? std::string{} : notice->text;
    }
    [[nodiscard]] std::size_t entrances_seen(api::App& app) {
        std::size_t found = 0;
        app.world().for_each_unordered<const gameplay_api::MapMarker>(
            [&](api::Entity entity, const gameplay_api::MapMarker& marker) {
                if (marker.kind == gameplay_api::MarkerKind::EntrancePortal &&
                    !app.world().has<api::RetiredEntity>(entity) && !app.world().has<api::RemoveNetEntity>(entity)) {
                    ++found;
                }
            });
        return found;
    }
};

class PortalsNetwork : public ::testing::TestWithParam<float> {};

TEST_P(PortalsNetwork, EnteringAndLeavingAgreeBetweenTheServerAndTheClient) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    EXPECT_EQ(session.area_on(client), "city");
    session.harness.client(0).queue_input("portal.enter");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    EXPECT_EQ(session.area_on(server), "city") << "nothing before the channel completes";
    EXPECT_TRUE(session.run_until([&] {
        return session.trips_on(client) == 1U && session.entrances_seen(client) == 1U &&
               client.world().has<gameplay_api::Protection>(session.body_on(client));
    }));
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_EQ(session.area_on(server), "dungeon");
    EXPECT_EQ(session.area_on(client), "dungeon");
    EXPECT_EQ(session.trips_on(server), 1U);
    EXPECT_EQ(session.trips_on(client), 1U);
    EXPECT_TRUE(server.world().has<gameplay_api::Protection>(session.body_on(server)));
    EXPECT_TRUE(client.world().has<gameplay_api::Protection>(session.body_on(client)));
    EXPECT_EQ(session.entrances_seen(client), 1U) << "the entrance reaches the client that arrived";
    // Out again through the entrance, inside the way-out time.
    session.harness.client(0).queue_input("portal.leave");
    EXPECT_TRUE(session.run_until([&] { return session.trips_on(client) == 2U && session.area_on(client) == "city"; }));
    EXPECT_EQ(session.area_on(server), "city");
    EXPECT_EQ(session.area_on(client), "city");
    EXPECT_EQ(session.trips_on(server), 2U);
    EXPECT_EQ(session.trips_on(client), 2U);
    EXPECT_FALSE(server.world().has<gameplay_api::Protection>(session.body_on(server)));
    EXPECT_FALSE(client.world().has<gameplay_api::Protection>(session.body_on(client)));
}

TEST_P(PortalsNetwork, ADisconnectInTheMiddleOfAChannelDoesNotStopIt) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    session.harness.client(0).queue_input("portal.enter");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    session.harness.client(0).close(session.harness.client_app(0).world());
    ASSERT_TRUE(session.run_until([&] { return session.trips_on(server) == 1U; }));
    session.run(10);  // a second trip, if there were one, would show now
    // As in Rust, the channel belongs to the body, not to the connection: this game has no module that removes a
    // leaver's body (`player_spawn` does that in a game), so the trip completes, once.
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_EQ(session.area_on(server), "dungeon");
    EXPECT_EQ(session.trips_on(server), 1U);
    EXPECT_EQ(session.teleports_seen, 1U);
    EXPECT_TRUE(server.world().has<gameplay_api::Protection>(session.body_on(server)));
}

TEST_P(PortalsNetwork, PressingTheKeyAgainInTheMiddleCancelsOnBothMachinesWithNoTrip) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    session.harness.client(0).queue_input("portal.interact");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    session.harness.client(0).queue_input("portal.interact");
    EXPECT_TRUE(session.run_until([&] { return session.channel_notice_on(client) == "Cancelled"; }));
    session.run(30);  // longer than the channel: a trip that was not cancelled would have happened by now
    EXPECT_FALSE(session.channeling_on(server));
    EXPECT_FALSE(session.channeling_on(client));
    EXPECT_EQ(session.channel_notice_on(server), "Cancelled");
    EXPECT_EQ(session.channel_notice_on(client), "Cancelled") << "the client is told why";
    EXPECT_EQ(session.area_on(server), "city");
    EXPECT_EQ(session.teleports_seen, 0U);
    EXPECT_EQ(session.trips_on(server), 0U);
}

TEST_P(PortalsNetwork, LeavingAfterTheWayOutClosedIsRefusedAndTheClientSeesTheNotice) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    api::App& client = session.harness.client_app(0);
    session.harness.client(0).queue_input("portal.enter");
    ASSERT_TRUE(session.run_until([&] { return session.area_on(server) == "dungeon"; }));
    session.run(40);  // longer than the 0.5 s way out
    const auto before = session.teleports_seen;
    session.harness.client(0).queue_input("portal.leave");
    EXPECT_TRUE(session.run_until([&] { return session.portal_notice_on(client) == "The way out is closed"; }));
    session.run(30);  // longer than a leave channel
    EXPECT_EQ(session.area_on(server), "dungeon") << "no way out any more";
    EXPECT_EQ(session.teleports_seen, before);
    EXPECT_EQ(session.portal_notice_on(server), "The way out is closed");
    EXPECT_EQ(session.portal_notice_on(client), "The way out is closed") << "the refusal reaches the client";
}

TEST_P(PortalsNetwork, ABodyRemovedInTheMiddleOfAChannelMakesNoTrip) {
    Session session(GetParam());
    api::App& server = session.harness.server_app();
    session.harness.client(0).queue_input("portal.enter");
    ASSERT_TRUE(session.run_until([&] { return session.channeling_on(server); }));
    // What `player_spawn` does when a player leaves a safe area: the body goes at once.
    server.world().add<api::RemoveNetEntity>(session.body_on(server));
    session.run(40);  // longer than the channel
    EXPECT_EQ(session.teleports_seen, 0U);
    EXPECT_EQ(session.entrances_seen(server), 1U) << "the permanent entrance is untouched";
    server.world().for_each_unordered<const gameplay_api::Announcement>([&](api::Entity entity,
                                                                            const gameplay_api::Announcement&) {
        EXPECT_TRUE(server.world().has<api::RetiredEntity>(entity) || server.world().has<api::RemoveNetEntity>(entity))
            << "no arrival was announced";
    });
}

INSTANTIATE_TEST_SUITE_P(Links, PortalsNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_entry_portals
