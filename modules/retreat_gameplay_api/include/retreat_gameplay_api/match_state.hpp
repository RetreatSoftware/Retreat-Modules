// The phase of the match (port of `match_state.rs`).
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// The entity name of the match: it carries MatchState and Scoreboard.
inline constexpr std::string_view match_entity_name = "match";

// Where the match is. Times are fixed simulation ticks. Make one with running() or finished(), which leave the fields
// of the other phase zero (equality and the wire compare all of them).
struct MatchPhase {
    enum class Kind : std::uint8_t { Running, Finished };

    Kind kind = Kind::Running;
    // Running: ticks left of the match.
    std::uint32_t ticks_left = 0;
    // Finished: who won (empty: a draw) and ticks until the next match.
    std::optional<PlayerId> winner;
    std::uint32_t ticks_until_restart = 0;

    [[nodiscard]] static MatchPhase running(std::uint32_t ticks_left) {
        return MatchPhase{.kind = Kind::Running, .ticks_left = ticks_left, .winner = {}, .ticks_until_restart = 0};
    }
    [[nodiscard]] static MatchPhase finished(std::optional<PlayerId> winner, std::uint32_t ticks_until_restart) {
        return MatchPhase{
            .kind = Kind::Finished, .ticks_left = 0, .winner = winner, .ticks_until_restart = ticks_until_restart};
    }
    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
        field("ticks_left", self.ticks_left);
        field("winner", self.winner);
        field("ticks_until_restart", self.ticks_until_restart);
    }
    [[nodiscard]] bool operator==(const MatchPhase&) const = default;
};

// The current phase: a component of the match entity. Owned by the match module; others only read it. A game without a
// match module has no such entity, and then everyone may fight.
struct MatchState {
    MatchPhase phase;

    // False only while a finished match shows its result.
    [[nodiscard]] bool allows_combat() const {
        return phase.kind != MatchPhase::Kind::Finished;
    }
    static constexpr engine_api::NetStateInfo net{.id = "gameplay.match"};
    static void net_fields(auto& self, auto&& field) {
        field("phase", self.phase);
    }
    [[nodiscard]] bool operator==(const MatchState&) const = default;
};

// The match just ended (message).
struct MatchEnded {
    std::optional<PlayerId> winner;
};

// A new match starts now: reset per-match state and respawn everyone (message).
struct MatchRestarted {};

}  // namespace retreat::gameplay_api
