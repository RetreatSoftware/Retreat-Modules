// The scoring rules, without an app.
#pragma once

#include <span>

#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_module_match/config.hpp"

namespace retreat::modules_match {

// A board with a zero line for each of `players`.
[[nodiscard]] gameplay_api::Scoreboard scoreboard_for(std::span<const gameplay_api::PlayerId> players);

// Counts one death. Players without a line (they left) neither lose nor gain.
void score_death(gameplay_api::Scoreboard& board, const gameplay_api::PlayerDied& death, const MatchConfig& config);

}  // namespace retreat::modules_match
