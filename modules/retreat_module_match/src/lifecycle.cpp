// Creating the match and moving it through its phases.
#include <algorithm>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_match/match_number.hpp"
#include "retreat_module_match/rules.hpp"

namespace retreat::modules_match {

namespace {

[[nodiscard]] std::uint32_t phase_ticks(float seconds, const engine_api::FixedTime& time) {
    return std::max<std::uint32_t>(gameplay_api::ticks_from_seconds(seconds, time.timestep_ns()), 1);
}

}  // namespace

gameplay_api::MatchState running_state(const MatchConfig& config, const engine_api::FixedTime& time) {
    return {.phase = gameplay_api::MatchPhase::running(phase_ticks(config.length_seconds, time))};
}

gameplay_api::MatchState finished_state(const gameplay_api::Scoreboard& board, const MatchConfig& config,
                                        const engine_api::FixedTime& time) {
    return {.phase = gameplay_api::MatchPhase::finished(board.winner(), phase_ticks(config.result_seconds, time))};
}

void spawn_match(engine_api::World& world, std::span<const gameplay_api::PlayerId> players) {
    const engine_api::Entity entity = world.spawn();
    // Not spawn_named: a retired match entity would still hold the name.
    if (const auto named = world.set_name(entity, gameplay_api::match_entity_name); !named) {
        // Only a retired entity of the name can be in the way, and naming allows that.
        world.despawn(entity);
        return;
    }
    world.add<gameplay_api::MatchState>(
        entity, running_state(world.resource<MatchConfig>(), world.resource<engine_api::FixedTime>()));
    world.add<gameplay_api::Scoreboard>(entity, scoreboard_for(players));
    world.add<gameplay_api::KillLog>(entity);
    world.add<MatchNumber>(entity);
}

std::vector<gameplay_api::PlayerId> present_players(engine_api::World& world) {
    std::vector<gameplay_api::PlayerId> players;
    world.for_each_named_in_name_order<gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player) {
            if (!world.has<engine_api::RetiredEntity>(entity)) {
                players.push_back(player);
            }
        });
    std::ranges::sort(players);
    return players;
}

std::optional<engine_api::Entity> find_match(engine_api::World& world) {
    std::optional<engine_api::Entity> found;
    world.for_each_named_in_name_order<gameplay_api::MatchState, gameplay_api::Scoreboard, gameplay_api::KillLog,
                                       MatchNumber>([&](engine_api::Entity entity, const gameplay_api::MatchState&,
                                                        const gameplay_api::Scoreboard&, const gameplay_api::KillLog&,
                                                        const MatchNumber&) {
        if (!found.has_value() && !world.has<engine_api::RetiredEntity>(entity)) {
            found = entity;
        }
    });
    return found;
}

void start_with_first_player(engine_api::World& world) {
    if (find_match(world).has_value()) {
        return;
    }
    const std::vector<gameplay_api::PlayerId> present = present_players(world);
    if (!present.empty()) {
        spawn_match(world, present);
    }
}

void score_and_advance(engine_api::World& world) {
    // Read every death, also while no match runs: a message never waits for a later tick.
    const auto deaths = gameplay_api::read_messages<gameplay_api::PlayerDied>(world);
    const std::optional<engine_api::Entity> entity = find_match(world);
    if (!entity.has_value()) {
        return;
    }
    const std::vector<gameplay_api::PlayerId> present = present_players(world);
    const MatchConfig& config = world.resource<MatchConfig>();
    const engine_api::FixedTime& time = world.resource<engine_api::FixedTime>();
    auto& state = world.get<gameplay_api::MatchState>(*entity);
    auto& board = world.get<gameplay_api::Scoreboard>(*entity);
    // One line per present player.
    gameplay_api::Scoreboard next = scoreboard_for(present);
    for (const gameplay_api::PlayerId player : present) {
        if (const gameplay_api::ScoreEntry* line = board.entry(player)) {
            next.entry_mut(player) = *line;
        }
    }
    const gameplay_api::MatchPhase phase = state.phase;
    if (phase.kind == gameplay_api::MatchPhase::Kind::Running) {
        auto& log = world.get<gameplay_api::KillLog>(*entity);
        for (const gameplay_api::PlayerDied& death : deaths) {
            score_death(next, death, config);
            log.push(death.victim, death.killer);
        }
        if (phase.ticks_left > 1) {
            state.phase = gameplay_api::MatchPhase::running(phase.ticks_left - 1);
        } else {
            state = finished_state(next, config, time);
            gameplay_api::write_message(world, gameplay_api::MatchEnded{.winner = next.winner()});
        }
    } else if (phase.ticks_until_restart > 1) {
        state.phase = gameplay_api::MatchPhase::finished(phase.winner, phase.ticks_until_restart - 1);
    } else {
        state = running_state(config, time);
        next = scoreboard_for(present);
        world.get<gameplay_api::KillLog>(*entity).clear();
        ++world.get<MatchNumber>(*entity).value;
        gameplay_api::write_message(world, gameplay_api::MatchRestarted{});
    }
    if (board != next) {
        board = next;
    }
}

}  // namespace retreat::modules_match
