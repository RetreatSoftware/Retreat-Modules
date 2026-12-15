// Taking damage and dying. Replaces tests/health/damage.rs, one test each:
// damage_is_applied_reported_and_kills_once, a_new_player_is_protected_for_one_second, kill_ignores_protection,
// nothing_hurts_while_a_finished_match_shows_its_result, falling_out_of_the_map_kills,
// a_game_changes_the_numbers_with_the_config, an_invalid_config_is_refused_at_startup, commands_name_what_is_wrong,
// there_are_at_most_the_maximum_of_players, a_heal_restores_hit_points_of_the_living_only.
#include <string_view>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"

namespace retreat::modules_health::testing {
namespace {

using gameplay_api::DamageCause;
using gameplay_api::PlayerId;

TEST(HealthDamage, IsAppliedReportedAndKillsOnce) {
    HealthApp app;
    app.ready_players(2);
    app.ok("health.damage 1 60 2");
    app.ticks(1);
    app.ok("assert.health 1 40");
    const Seen first = app.take_seen();
    ASSERT_EQ(first.applied.size(), 1U);
    EXPECT_EQ(first.applied[0].target, PlayerId{1});
    EXPECT_EQ(first.applied[0].amount, 60U);
    EXPECT_EQ(first.applied[0].attacker, PlayerId{2});
    EXPECT_EQ(first.applied[0].cause, DamageCause::Hitscan);
    EXPECT_EQ(first.applied[0].remaining, 40U);
    // Two hits in one tick: the second finds nobody alive.
    app.ok("health.damage 1 100 2");
    app.ok("health.damage 1 100 2");
    app.ticks(1);
    app.ok("assert.health_dead 1");
    const Seen second = app.take_seen();
    EXPECT_EQ(second.applied.size(), 1U);
    ASSERT_EQ(second.died.size(), 1U);
    EXPECT_EQ(second.died[0].victim, PlayerId{1});
    EXPECT_EQ(second.died[0].killer, PlayerId{2});
    EXPECT_EQ(second.died[0].cause, DamageCause::Hitscan);
    app.ok("assert.health 2 100");
}

TEST(HealthDamage, ANewPlayerIsProtectedForOneSecond) {
    HealthApp late;
    late.ok("health.add_dummy 1");
    late.ticks(1);
    late.ticks(protection_ticks - 1);
    late.ok("health.damage 1 10");
    late.ticks(1);
    late.ok("assert.health 1 90");

    HealthApp early;
    early.ok("health.add_dummy 1");
    early.ticks(protection_ticks - 1);
    early.ok("health.damage 1 10");
    early.ticks(1);
    early.ok("assert.health 1 100");
    EXPECT_TRUE(early.take_seen().applied.empty());
}

TEST(HealthDamage, KillIgnoresProtection) {
    HealthApp app;
    app.ok("health.add_dummy 1");
    app.ticks(1);
    app.ok("health.kill 1");
    app.ticks(1);
    app.ok("assert.health_dead 1");
    const Seen seen = app.take_seen();
    ASSERT_EQ(seen.died.size(), 1U);
    EXPECT_FALSE(seen.died[0].killer.has_value());
    EXPECT_EQ(seen.died[0].cause, DamageCause::World);
    EXPECT_EQ(app.app.world().count<gameplay_api::RespawnTimer>(), 1U);
}

TEST(HealthDamage, NothingHurtsWhileAFinishedMatchShowsItsResult) {
    HealthApp app;
    app.ready_players(1);
    // As the match module would; this module only reads it.
    engine_api::World& world = app.app.world();
    const auto match = world.spawn_named(gameplay_api::match_entity_name);
    ASSERT_TRUE(match.has_value());
    world.add<gameplay_api::MatchState>(
        match.value_or(engine_api::Entity{}),
        gameplay_api::MatchState{.phase = gameplay_api::MatchPhase::finished(std::nullopt, 100)});
    app.ok("health.damage 1 100");
    app.ok("health.kill 1");
    app.ticks(1);
    app.ok("assert.health 1 100");
}

TEST(HealthDamage, FallingOutOfTheMapKills) {
    HealthApp app;
    app.ready_players(1);
    app.app.world().get<engine_api::Transform>(app.player(1)).translation.y = -11.0F;
    app.ticks(1);
    app.ok("assert.health_dead 1");
}

TEST(HealthDamage, AGameChangesTheNumbersWithTheConfig) {
    HealthApp app(HealthConfig{.max_health = 30, .spawn_protection_seconds = 0.0F});
    app.ok("health.add_dummy 1");
    app.ticks(1);
    app.ok("health.damage 1 10");
    app.ticks(1);
    app.ok("assert.health 1 20");
}

TEST(HealthDamage, AnInvalidConfigIsRefusedAtStartup) {
    engine_api::App app;
    app.insert_resource(HealthConfig{.max_health = 0});
    try {
        install_health(app);
        FAIL() << "installed";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string_view(error.what()).find("max_health"), std::string_view::npos) << error.what();
    }
}

TEST(HealthDamage, CommandsNameWhatIsWrong) {
    HealthApp app;
    app.ready_players(1);
    for (const auto& [line, expected] : {
             std::pair{"health.damage 9 1", "no player 9"},
             std::pair{"health.damage 1", "usage: health.damage"},
             std::pair{"health.add_dummy 1", "already exists"},
             std::pair{"assert.health 1 5", "has 100 hit points, expected 5"},
             std::pair{"assert.health_dead 1", "is alive"},
         }) {
        const std::string error = app.error_of(line);
        EXPECT_NE(error.find(expected), std::string::npos) << line << ": " << error;
    }
}

TEST(HealthDamage, ThereAreAtMostTheMaximumOfPlayers) {
    HealthApp app;
    for (std::size_t id = 0; id < gameplay_api::max_players; ++id) {
        app.ok(std::format("health.add_dummy {}", id));
    }
    const std::string error = app.error_of("health.add_dummy 100");
    EXPECT_NE(error.find("already 8 players"), std::string::npos) << error;
}

TEST(HealthDamage, AHealRestoresHitPointsOfTheLivingOnly) {
    HealthApp app;
    app.ready_players(2);
    app.ok("health.damage 1 70");
    app.ticks(1);
    app.ok("health.kill 2");
    app.ticks(1);
    for (const std::uint32_t player : {1U, 2U}) {
        gameplay_api::write_message(app.app.world(),
                                    gameplay_api::HealRequested{.player = {.value = player}, .amount = 50});
    }
    app.ticks(1);
    app.ok("assert.health 1 80");
    app.ok("assert.health 2 0");
}

}  // namespace
}  // namespace retreat::modules_health::testing
