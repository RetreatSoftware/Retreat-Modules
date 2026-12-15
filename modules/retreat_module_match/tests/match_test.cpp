// The match module alone: players are bare `PlayerId` entities and deaths are written by the test, as a health
// module would. Each test replaces the Rust test of crates/retreat_module_match/tests/match/main.rs that has the same
// name in CamelCase.
#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_module_match/config.hpp"
#include "retreat_module_match/module.hpp"

namespace retreat::modules_match {
namespace {

using gameplay_api::PlayerDied;
using gameplay_api::PlayerId;

// 2 s match and 1 s result at 64 ticks per second.
constexpr std::uint32_t length_ticks = 128;
constexpr std::uint32_t result_ticks = 64;

struct Harness {
    engine_api::App app;
    std::vector<gameplay_api::MatchEnded> ended;
    std::size_t restarted = 0;

    explicit Harness(const MatchConfig& config = {.length_seconds = 2.0F, .result_seconds = 1.0F}) {
        app.world().insert_resource<MatchConfig>(config);
        install_match(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
    }

    engine_api::World& world() {
        return app.world();
    }

    engine_api::Entity join(std::uint32_t id) {
        const PlayerId player{.value = id};
        const auto entity = world().spawn_named(gameplay_api::player_entity_name(player));
        EXPECT_TRUE(entity.has_value());
        const engine_api::Entity spawned = entity.value_or(engine_api::Entity{});
        world().add<PlayerId>(spawned, player);
        return spawned;
    }

    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    void ok(const std::string& line) {
        EXPECT_EQ(run(line), "") << line;
    }

    // Counts the messages sent since the last call, then clears them as the end of a tick does.
    void drain() {
        for (const auto& message : gameplay_api::read_messages<gameplay_api::MatchEnded>(world())) {
            ended.push_back(message);
        }
        restarted += gameplay_api::read_messages<gameplay_api::MatchRestarted>(world()).size();
        app.run_schedule(engine_api::Schedule::FixedLast);
    }

    void ticks(std::uint32_t count) {
        for (std::uint32_t tick = 0; tick < count; ++tick) {
            app.run_schedule(engine_api::Schedule::FixedUpdate);
            drain();
        }
    }

    void die(std::uint32_t victim, std::optional<std::uint32_t> killer) {
        PlayerDied death;
        death.victim = {.value = victim};
        death.cause = gameplay_api::DamageCause::Hitscan;
        if (killer.has_value()) {
            death.killer = PlayerId{.value = *killer};
        }
        gameplay_api::write_message(world(), death);
    }

    template <class T>
    const T& on_match() {
        const auto entity = world().find_by_name(gameplay_api::match_entity_name);
        EXPECT_TRUE(entity.has_value());
        return world().get<T>(entity.value_or(engine_api::Entity{}));
    }

    std::vector<std::string> heard() {
        std::vector<std::string> ids;
        auto& requests = world().resource<engine_api::SoundEvents>().requests;
        ids.reserve(requests.size());
        for (const auto& event : requests) {
            ids.push_back(event.id);
        }
        requests.clear();
        return ids;
    }
};

TEST(Match, TheMatchStartsWithTheFirstPlayerNotBefore) {
    Harness game;
    game.ticks(5);
    EXPECT_NE(game.run("assert.match_running").find("no match yet"), std::string::npos);
    game.join(1);
    game.ticks(1);
    game.ok("assert.match_running");
    game.ok("assert.match_score 1 0");
    EXPECT_TRUE(game.world().find_by_name(gameplay_api::match_entity_name).has_value());
}

TEST(Match, KillsScoreAndSelfKillsAndWorldDeathsCostAPoint) {
    Harness game;
    game.join(1);
    game.join(2);
    game.ticks(1);
    game.die(2, 1);
    game.ticks(1);
    game.die(2, 1);
    game.die(1, 1);
    game.ticks(1);
    game.die(2, std::nullopt);
    // A killer who already left scores nothing; the death still counts.
    game.die(2, 9);
    game.ticks(1);
    game.ok("assert.match_score 1 1");
    game.ok("assert.match_score 2 -1");
    std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>> lines;
    for (const auto& entry : game.on_match<gameplay_api::Scoreboard>().standings()) {
        lines.emplace_back(entry.player.value, entry.kills, entry.deaths);
    }
    const std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>> expected{{1, 2, 1}, {2, 0, 4}};
    EXPECT_EQ(lines, expected);
}

TEST(Match, TimeEndsTheMatchNamesTheWinnerAndRestartsIt) {
    Harness game;
    game.join(1);
    game.join(2);
    game.ticks(length_ticks - 1);
    game.ok("assert.match_running");
    // A death in the last tick counts.
    game.die(1, 2);
    game.ticks(1);
    game.ok("assert.match_finished");
    game.ok("assert.match_winner 2");
    ASSERT_EQ(game.ended.size(), 1U);
    EXPECT_EQ(game.ended[0].winner, PlayerId{.value = 2});
    // Deaths after the end do not score.
    game.die(2, 1);
    game.ticks(result_ticks - 1);
    game.ok("assert.match_finished");
    game.ok("assert.match_score 1 0");
    EXPECT_EQ(game.restarted, 0U);
    game.ticks(1);
    game.ok("assert.match_running");
    game.ok("assert.match_score 2 0");
    EXPECT_EQ(game.restarted, 1U);
}

TEST(Match, TheScoreboardFollowsWhoIsPresent) {
    Harness game;
    const engine_api::Entity first = game.join(1);
    game.join(2);
    game.ticks(1);
    game.die(1, 2);
    game.ticks(1);
    game.world().despawn(first);
    game.join(3);
    game.ticks(1);
    game.ok("assert.match_score 2 1");
    game.ok("assert.match_score 3 0");
    EXPECT_NE(game.run("assert.match_score 1 -1").find("player 1 has no score line"), std::string::npos);
}

TEST(Match, CommandsStartEndAndRestart) {
    Harness game;
    game.ok("match.start");
    game.ok("assert.match_running");
    EXPECT_NE(game.run("match.start").find("already running"), std::string::npos);
    game.ok("match.end");
    game.ok("assert.match_winner draw");
    EXPECT_NE(game.run("match.end"), "");
    game.drain();
    EXPECT_EQ(game.ended.size(), 1U);
    game.ok("match.start");
    game.ok("assert.match_running");
    game.ok("match.restart");
    game.drain();
    EXPECT_EQ(game.restarted, 2U);
}

TEST(Match, AnInvalidConfigIsRefusedAtStartup) {
    engine_api::App app;
    app.world().insert_resource<MatchConfig>({.length_seconds = 0.0F});
    try {
        install_match(app);
        ADD_FAILURE() << "installed";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("length_seconds"), std::string::npos) << error.what();
    }
}

TEST(Match, DeathsAreLoggedForEveryoneToSeeAndForgottenWithTheMatch) {
    Harness game;
    game.join(1);
    game.join(2);
    game.ticks(1);
    game.die(2, 1);
    game.ticks(1);
    const auto& log = game.on_match<gameplay_api::KillLog>();
    ASSERT_EQ(log.entries().size(), 1U);
    EXPECT_EQ(log.entries()[0].number, 0U);
    EXPECT_EQ(log.entries()[0].victim, PlayerId{.value = 2});
    EXPECT_EQ(log.entries()[0].killer, PlayerId{.value = 1});
    game.ok("match.restart");
    EXPECT_TRUE(game.on_match<gameplay_api::KillLog>().entries().empty());
    // The command's messages are read out before the next tick.
    game.drain();
    game.die(1, std::nullopt);
    game.ticks(1);
    ASSERT_EQ(game.on_match<gameplay_api::KillLog>().entries().size(), 1U);
    EXPECT_EQ(game.on_match<gameplay_api::KillLog>().entries()[0].number, 1U);
}

TEST(Match, TheClockOfTheCurrentPhaseCanBeSet) {
    Harness game;
    EXPECT_NE(game.run("match.set_clock 1"), "") << "no match";
    game.join(1);
    game.ticks(1);
    game.ok("match.set_clock 0.5");
    game.ok("assert.match_clock 0.49 0.5");
    game.ticks(32);
    game.ok("assert.match_finished");
    game.ok("match.set_clock 100");
    game.ticks(result_ticks);
    game.ok("assert.match_finished");
    EXPECT_NE(game.run("match.set_clock 0"), "");
}

TEST(Match, EveryEndAndEveryNewMatchIsHeardOnce) {
    Harness game;
    auto& config = game.world().resource<MatchConfig>();
    config.start_sound = gameplay_api::SoundCue{.path = "sounds/start.wav", .volume = 0.5F};
    config.end_sound = gameplay_api::SoundCue{.path = "sounds/end.wav", .volume = 0.5F};
    game.join(1);
    game.ticks(5);
    EXPECT_TRUE(game.heard().empty()) << "joining is silent";
    game.ticks(length_ticks + result_ticks + 5);
    EXPECT_EQ(game.heard(), (std::vector<std::string>{"match/0/end", "match/1/start"}));
    game.ok("match.restart");
    game.ticks(3);
    EXPECT_EQ(game.heard(), std::vector<std::string>{"match/2/start"});
}

}  // namespace
}  // namespace retreat::modules_match
