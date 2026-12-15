// `match.*` and `assert.match_*`. None is allowed for clients: only the server and scripts run them.
#include <array>
#include <charconv>
#include <cmath>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_args.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_match/match_number.hpp"
#include "retreat_module_match/rules.hpp"

namespace retreat::modules_match {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandError;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::World;
using gameplay_api::MatchPhase;

[[nodiscard]] std::string seconds_text(double value) {
    std::array<char, 400> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed);
    return {text.data(), result.ptr};
}

// The phase as the Rust build printed it in assert messages.
[[nodiscard]] std::string phase_text(const MatchPhase& phase) {
    if (phase.kind == MatchPhase::Kind::Running) {
        return "Running { ticks_left: " + std::to_string(phase.ticks_left) + " }";
    }
    const std::string winner =
        phase.winner.has_value() ? "Some(PlayerId(" + std::to_string(phase.winner->value) + "))" : "None";
    return "Finished { winner: " + winner + ", ticks_until_restart: " + std::to_string(phase.ticks_until_restart) +
           " }";
}

[[nodiscard]] std::expected<engine_api::Entity, CommandError> require_match(World& world, const CommandArgs& args) {
    const auto found = find_match(world);
    if (!found.has_value()) {
        return std::unexpected(
            args.failure("there is no match yet; it starts with the first player or with match.start"));
    }
    return *found;
}

void restart(World& world) {
    const auto entity = find_match(world);
    if (!entity.has_value()) {
        return;
    }
    const auto present = present_players(world);
    world.add<gameplay_api::MatchState>(
        *entity, running_state(world.resource<MatchConfig>(), world.resource<engine_api::FixedTime>()));
    world.add<gameplay_api::Scoreboard>(*entity, scoreboard_for(present));
    if (auto* log = world.try_get<gameplay_api::KillLog>(*entity)) {
        log->clear();
    }
    if (auto* number = world.try_get<MatchNumber>(*entity)) {
        ++number->value;
    }
    gameplay_api::write_message(world, gameplay_api::MatchRestarted{});
}

CommandResult start_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto found = find_match(world);
    if (!found.has_value()) {
        spawn_match(world, present_players(world));
        return CommandOutcome::proceed();
    }
    if (world.get<gameplay_api::MatchState>(*found).phase.kind == MatchPhase::Kind::Running) {
        return std::unexpected(args.failure("a match is already running; use match.restart"));
    }
    restart(world);
    return CommandOutcome::proceed();
}

CommandResult end_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto entity = require_match(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    if (world.get<gameplay_api::MatchState>(*entity).phase.kind != MatchPhase::Kind::Running) {
        return std::unexpected(args.failure("the match is already finished"));
    }
    const gameplay_api::Scoreboard board = world.get<gameplay_api::Scoreboard>(*entity);
    world.add<gameplay_api::MatchState>(
        *entity, finished_state(board, world.resource<MatchConfig>(), world.resource<engine_api::FixedTime>()));
    gameplay_api::write_message(world, gameplay_api::MatchEnded{.winner = board.winner()});
    return CommandOutcome::proceed();
}

CommandResult restart_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (const auto entity = require_match(world, args); !entity) {
        return std::unexpected(entity.error());
    }
    restart(world);
    return CommandOutcome::proceed();
}

// How long the current phase still lasts (the match, or the pause on its result).
CommandResult set_clock_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto seconds = args.parse<float>(0, "seconds");
    if (!seconds) {
        return std::unexpected(seconds.error());
    }
    if (!(std::isfinite(*seconds) && *seconds > 0.0F)) {
        return std::unexpected(args.failure("the seconds must be more than 0"));
    }
    const auto entity = require_match(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const std::uint32_t ticks = std::max<std::uint32_t>(
        gameplay_api::ticks_from_seconds(*seconds, world.resource<engine_api::FixedTime>().timestep_ns()), 1);
    MatchPhase& phase = world.get<gameplay_api::MatchState>(*entity).phase;
    if (phase.kind == MatchPhase::Kind::Running) {
        phase.ticks_left = ticks;
    } else {
        phase.ticks_until_restart = ticks;
    }
    return CommandOutcome::proceed();
}

CommandResult assert_clock_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto least = args.parse<double>(0, "least seconds");
    if (!least) {
        return std::unexpected(least.error());
    }
    const auto most = args.parse<double>(1, "most seconds");
    if (!most) {
        return std::unexpected(most.error());
    }
    const auto entity = require_match(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const MatchPhase phase = world.get<gameplay_api::MatchState>(*entity).phase;
    const std::uint32_t ticks = phase.kind == MatchPhase::Kind::Running ? phase.ticks_left : phase.ticks_until_restart;
    const double left =
        static_cast<double>(world.resource<engine_api::FixedTime>().timestep_ns()) / 1.0e9 * static_cast<double>(ticks);
    if (!(left >= *least && left <= *most)) {
        return std::unexpected(args.failure(seconds_text(left) + " seconds are left, expected " + seconds_text(*least) +
                                            " to " + seconds_text(*most)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_phase(World& world, const CommandArgs& args, MatchPhase::Kind wanted, std::string_view what) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto entity = require_match(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const MatchPhase phase = world.get<gameplay_api::MatchState>(*entity).phase;
    if (phase.kind != wanted) {
        return std::unexpected(args.failure("the match is not " + std::string(what) + ": " + phase_text(phase)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_running_command(World& world, const CommandArgs& args) {
    return assert_phase(world, args, MatchPhase::Kind::Running, "running");
}

CommandResult assert_finished_command(World& world, const CommandArgs& args) {
    return assert_phase(world, args, MatchPhase::Kind::Finished, "finished");
}

CommandResult assert_score_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::uint32_t>(0, "player");
    if (!id) {
        return std::unexpected(id.error());
    }
    const auto expected = args.parse<std::int32_t>(1, "points");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto entity = require_match(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const gameplay_api::ScoreEntry* line =
        world.get<gameplay_api::Scoreboard>(*entity).entry(gameplay_api::PlayerId{.value = *id});
    if (line == nullptr) {
        return std::unexpected(args.failure("player " + std::to_string(*id) + " has no score line"));
    }
    if (line->points != *expected) {
        return std::unexpected(args.failure("player " + std::to_string(*id) + " has " + std::to_string(line->points) +
                                            " points, expected " + std::to_string(*expected)));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_winner_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto text = args.parse<std::string>(0, "player|draw");
    if (!text) {
        return std::unexpected(text.error());
    }
    std::optional<gameplay_api::PlayerId> expected;
    if (*text != "draw") {
        const auto id = args.parse<std::uint32_t>(0, "player|draw");
        if (!id) {
            return std::unexpected(id.error());
        }
        expected = gameplay_api::PlayerId{.value = *id};
    }
    const auto entity = require_match(world, args);
    if (!entity) {
        return std::unexpected(entity.error());
    }
    const MatchPhase phase = world.get<gameplay_api::MatchState>(*entity).phase;
    if (phase.kind != MatchPhase::Kind::Finished || phase.winner != expected) {
        return std::unexpected(args.failure("expected the winner `" + *text + "`, the match is " + phase_text(phase)));
    }
    return CommandOutcome::proceed();
}

}  // namespace

void register_match_commands(engine_api::App& app) {
    engine_api::register_command(app, "match.start", "match.start", &start_command);
    engine_api::register_command(app, "match.end", "match.end", &end_command);
    engine_api::register_command(app, "match.restart", "match.restart", &restart_command);
    engine_api::register_command(app, "match.set_clock", "match.set_clock <seconds>", &set_clock_command);
    engine_api::register_command(app, "assert.match_clock", "assert.match_clock <least seconds> <most seconds>",
                                 &assert_clock_command);
    engine_api::register_command(app, "assert.match_running", "assert.match_running", &assert_running_command);
    engine_api::register_command(app, "assert.match_finished", "assert.match_finished", &assert_finished_command);
    engine_api::register_command(app, "assert.match_score", "assert.match_score <player> <points>",
                                 &assert_score_command);
    engine_api::register_command(app, "assert.match_winner", "assert.match_winner <player|draw>",
                                 &assert_winner_command);
}

}  // namespace retreat::modules_match
