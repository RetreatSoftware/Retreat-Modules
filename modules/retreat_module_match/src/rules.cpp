#include "retreat_module_match/rules.hpp"

#include <array>
#include <cmath>
#include <string>
#include <utility>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_match {

std::expected<void, gameplay_api::GameplayError> MatchConfig::validate() const {
    const std::array<std::pair<const char*, float>, 2> seconds{
        {{"length_seconds", length_seconds}, {"result_seconds", result_seconds}}};
    for (const auto& [field, value] : seconds) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            return std::unexpected(gameplay_api::invalid_data(std::string(field) + " must be more than 0, got " +
                                                              engine_api::display_number(value)));
        }
    }
    const std::array<const std::optional<gameplay_api::SoundCue>*, 2> cues{&start_sound, &end_sound};
    return gameplay_api::validate_cues(cues);
}

gameplay_api::Scoreboard scoreboard_for(std::span<const gameplay_api::PlayerId> players) {
    gameplay_api::Scoreboard board;
    for (const gameplay_api::PlayerId player : players) {
        board.entry_mut(player);
    }
    return board;
}

void score_death(gameplay_api::Scoreboard& board, const gameplay_api::PlayerDied& death, const MatchConfig& config) {
    std::optional<gameplay_api::PlayerId> killer = death.killer;
    if (killer == death.victim) {
        killer.reset();
    }
    if (board.entry(death.victim) != nullptr) {
        gameplay_api::ScoreEntry& victim = board.entry_mut(death.victim);
        ++victim.deaths;
        if (!killer.has_value()) {
            victim.points += config.points_per_self_kill;
        }
    }
    if (killer.has_value() && board.entry(*killer) != nullptr) {
        gameplay_api::ScoreEntry& entry = board.entry_mut(*killer);
        ++entry.kills;
        entry.points += config.points_per_kill;
    }
}

}  // namespace retreat::modules_match
