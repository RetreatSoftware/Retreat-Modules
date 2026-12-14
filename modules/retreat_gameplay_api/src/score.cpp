#include "retreat_gameplay_api/score.hpp"

#include <algorithm>
#include <tuple>

namespace retreat::gameplay_api {

ScoreEntry& Scoreboard::entry_mut(PlayerId player) {
    auto found = std::ranges::lower_bound(entries_, player, {}, &ScoreEntry::player);
    if (found == entries_.end() || found->player != player) {
        found = entries_.insert(found, ScoreEntry{.player = player});
    }
    return *found;
}

const ScoreEntry* Scoreboard::entry(PlayerId player) const {
    const auto found = std::ranges::find(entries_, player, &ScoreEntry::player);
    return found == entries_.end() ? nullptr : &*found;
}

void Scoreboard::remove(PlayerId player) {
    std::erase_if(entries_, [player](const ScoreEntry& entry) { return entry.player == player; });
}

std::vector<ScoreEntry> Scoreboard::standings() const {
    std::vector<ScoreEntry> ranked = entries_;
    // A total order: player ids are unique.
    std::ranges::sort(ranked, [](const ScoreEntry& left, const ScoreEntry& right) {
        return std::tuple(right.points, left.deaths, left.player) < std::tuple(left.points, right.deaths, right.player);
    });
    return ranked;
}

std::optional<PlayerId> Scoreboard::winner() const {
    const std::vector<ScoreEntry> ranked = standings();
    if (ranked.empty() || (ranked.size() > 1 && ranked[1].points >= ranked[0].points)) {
        return std::nullopt;
    }
    return ranked[0].player;
}

}  // namespace retreat::gameplay_api
