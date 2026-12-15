// Coming back. Replaces tests/health/respawn.rs:
// the_dead_respawn_after_the_delay_at_the_spawn_point_farthest_from_the_living,
// a_restart_respawns_everyone_on_different_points, without_a_map_players_respawn_where_they_are,
// firing_ends_the_spawn_protection, the_spawn_choice_is_the_farthest_point_and_the_first_on_a_tie.
#include "harness.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"

namespace retreat::modules_health::testing {
namespace {

TEST(HealthRespawn, TheSpawnChoiceIsTheFarthestPointAndTheFirstOnATie) {
    const std::vector<gameplay_api::SpawnPoint> points{{.feet = {-10.0F, 0.0F, 0.0F}, .yaw = 0.0F},
                                                       {.feet = {0.0F, 0.0F, 0.0F}, .yaw = 0.0F},
                                                       {.feet = {10.0F, 0.0F, 0.0F}, .yaw = 0.0F}};
    const auto choose = [&](const std::vector<Vec3>& occupied) {
        return gameplay_api::choose_spawn_point(points, occupied);
    };
    EXPECT_FALSE(gameplay_api::choose_spawn_point({}, {}).has_value());
    EXPECT_EQ(choose({}), 0U);
    EXPECT_EQ(choose({points[0].feet}), 2U);
    EXPECT_EQ(choose({Vec3{}}), 0U);
    EXPECT_EQ(choose({points[0].feet, points[2].feet}), 1U);
}

TEST(HealthRespawn, TheDeadRespawnAfterTheDelayFarthestFromTheLiving) {
    HealthApp app;
    app.ready_players(2);
    // Dummies start apart: the first point, then the farthest one from it.
    EXPECT_EQ(app.position(1), (Vec3{0.0F, 0.9F, 20.0F}));
    EXPECT_EQ(app.position(2), (Vec3{0.0F, 0.9F, -20.0F}));
    app.ok("health.kill 1");
    app.ticks(1);
    static_cast<void>(app.take_seen());
    app.ticks(respawn_ticks - 1);
    app.ok("assert.health_dead 1");
    app.ticks(1);
    app.ok("assert.health 1 100");
    const Seen seen = app.take_seen();
    ASSERT_EQ(seen.respawned.size(), 1U);
    EXPECT_EQ(seen.respawned[0].player, gameplay_api::PlayerId{1});
    // Player 2 stands on the second point; the first is the farthest.
    EXPECT_EQ(seen.respawned[0].spawn.feet, (Vec3{0.0F, 0.0F, 20.0F}));
    // Protected again.
    app.ok("health.damage 1 50");
    app.ticks(1);
    app.ok("assert.health 1 100");
}

TEST(HealthRespawn, ARestartRespawnsEveryoneOnDifferentPoints) {
    HealthApp app;
    app.ready_players(3);
    app.ok("health.kill 2");
    app.ok("health.damage 1 10");
    app.ticks(1);
    static_cast<void>(app.take_seen());
    gameplay_api::write_message(app.app.world(), gameplay_api::MatchRestarted{});
    app.ticks(1);
    app.ok("assert.health 1 100");
    app.ok("assert.health 2 100");
    const Seen seen = app.take_seen();
    std::vector<std::uint32_t> order;
    order.reserve(seen.respawned.size());
    for (const auto& message : seen.respawned) {
        order.push_back(message.player.value);
    }
    EXPECT_EQ(order, (std::vector<std::uint32_t>{1, 2, 3}));
    EXPECT_NE(app.position(1), app.position(2));
    EXPECT_NE(app.position(2), app.position(3));
    EXPECT_NE(app.position(1), app.position(3));
    // The old respawn timer of player 2 is gone: nothing else happens later.
    app.ticks(respawn_ticks + 1);
    EXPECT_TRUE(app.take_seen().respawned.empty());
}

TEST(HealthRespawn, WithoutAMapPlayersRespawnWhereTheyAre) {
    HealthApp app;
    app.ready_players(1);
    app.app.world().resource<gameplay_api::SpawnPoints>().points.clear();
    const Vec3 before = app.position(1);
    app.ok("health.kill 1");
    app.ticks(respawn_ticks + 1);
    app.ok("assert.health 1 100");
    EXPECT_EQ(app.position(1), before);
    const Seen seen = app.take_seen();
    ASSERT_EQ(seen.respawned.size(), 1U);
    EXPECT_EQ(seen.respawned[0].spawn.feet, gameplay_api::CharacterSize{}.feet(before));
}

TEST(HealthRespawn, FiringEndsTheSpawnProtection) {
    HealthApp app;
    app.ok("health.add_dummy 1");
    app.ticks(1);
    gameplay_api::write_message(app.app.world(), gameplay_api::PlayerFired{.player = {.value = 1}});
    app.ok("health.damage 1 10");
    app.ticks(1);
    app.ok("assert.health 1 90");
}

}  // namespace
}  // namespace retreat::modules_health::testing
