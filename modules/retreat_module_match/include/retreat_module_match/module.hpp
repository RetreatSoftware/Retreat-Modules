// Match module: a timed free-for-all. The server decides; clients run the same systems as prediction and are
// corrected by the engine.
//
// - The match is one entity named `match` with the contract's MatchState and Scoreboard. It is created when the first
//   player (PlayerId) appears, or by `match.start`.
// - The scoreboard has one line per present player.
// - While running, each PlayerDied scores (a kill of another player, or a penalty for a self-kill or a world death),
//   goes into the contract's KillLog, and the clock counts down. At zero the match is finished and MatchEnded names
//   the winner (empty is a draw).
// - A finished match shows its result for a while, then restarts: scores are cleared and MatchRestarted is sent, on
//   which other modules reset themselves.
//
// Without a health module no deaths arrive; the timer still runs. Numbers: MatchConfig (config.hpp).
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_match {

// Adds the match rules and commands. Insert a MatchConfig before to change the numbers.
void install_match(engine_api::App& app);

}  // namespace retreat::modules_match
