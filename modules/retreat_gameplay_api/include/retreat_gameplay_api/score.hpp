// The score of the running match (port of `score.rs`).
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// One player's line.
struct ScoreEntry {
    PlayerId player;
    // What ranks players; may be negative.
    std::int32_t points = 0;
    std::uint32_t kills = 0;
    std::uint32_t deaths = 0;

    static void net_fields(auto& self, auto&& field) {
        field("player", self.player);
        field("points", self.points);
        field("kills", self.kills);
        field("deaths", self.deaths);
    }
    [[nodiscard]] bool operator==(const ScoreEntry&) const = default;
};

// Every player's score: a component of the match entity (match_entity_name). Owned by the match module; others only
// read it.
class Scoreboard {
public:
    // The entry of `player`, created with zeros if missing. Invalidated by the next change.
    ScoreEntry& entry_mut(PlayerId player);
    // nullptr when the player has no entry.
    [[nodiscard]] const ScoreEntry* entry(PlayerId player) const;
    void remove(PlayerId player);
    void clear() {
        entries_.clear();
    }
    // Display order: most points, then fewest deaths, then lowest player id.
    [[nodiscard]] std::vector<ScoreEntry> standings() const;
    // The only player with the most points; empty when there is none or a tie for first (a draw).
    [[nodiscard]] std::optional<PlayerId> winner() const;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.scoreboard"};
    static void net_fields(auto& self, auto&& field) {
        field("entries", self.entries_);
    }
    [[nodiscard]] bool operator==(const Scoreboard&) const = default;

private:
    // Sorted by player id, one entry per player.
    std::vector<ScoreEntry> entries_;
};

}  // namespace retreat::gameplay_api
