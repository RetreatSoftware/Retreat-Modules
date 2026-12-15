// What the HUD shows of the match: clock, result, scoreboard and the kill feed (port of match_view.rs). Pure.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/kill_log.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/roster.hpp"
#include "retreat_gameplay_api/score.hpp"

namespace retreat::modules_combat_hud {

// The match as this machine knows it; each part is absent when no module provides it.
struct MatchInput {
    std::optional<gameplay_api::MatchState> state;
    std::optional<gameplay_api::Scoreboard> board;
    // This machine's player, marked on the scoreboard.
    std::optional<gameplay_api::PlayerId> own;
    // The scoreboard is asked for (button held or switched on).
    bool scoreboard_wanted = false;
    // Length of one tick.
    engine_api::DurationNs timestep_ns = engine_api::default_fixed_timestep_ns;
};

// A line about a player, shown in that player's color (empty: about nobody).
struct PlayerLine {
    std::optional<gameplay_api::PlayerId> player;
    std::string text;
    [[nodiscard]] bool operator==(const PlayerLine&) const = default;
};

// What is shown: empty hides the widgets.
struct MatchView {
    // Time left, or the countdown to the next match.
    std::optional<std::string> clock;
    std::optional<PlayerLine> result;
    std::optional<std::string> score_head;
    // One line per player on the scoreboard, best first.
    std::vector<PlayerLine> score_rows;
    [[nodiscard]] bool operator==(const MatchView&) const = default;
};

[[nodiscard]] MatchView match_view(const MatchInput& input, const gameplay_api::PlayerRoster& roster);

// One line of the kill feed, in the killer's color (the victim's without one).
[[nodiscard]] PlayerLine kill_line(const gameplay_api::KillEntry& entry, const gameplay_api::PlayerRoster& roster);

// The deaths this machine is showing. Not shared state: each machine times its own.
class KillFeed {
public:
    // One tick: older lines age, deaths that are new in `log` (nullptr: no log) appear for `lifetime` ticks. The first
    // log seen shows nothing (a player who joins late missed those deaths).
    void tick(const gameplay_api::KillLog* log, std::uint32_t lifetime);
    // The latest `most` deaths, oldest first.
    [[nodiscard]] std::vector<gameplay_api::KillEntry> latest(std::size_t most) const;

private:
    struct Shown {
        gameplay_api::KillEntry entry;
        std::uint32_t ticks_left = 0;
    };
    // The log's next number when last seen; empty before there was a log.
    std::optional<std::uint32_t> seen_;
    // Oldest first.
    std::vector<Shown> shown_;
};

}  // namespace retreat::modules_combat_hud
