// What the match module's own files share.
#pragma once

#include <optional>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/score.hpp"
#include "retreat_module_match/config.hpp"

namespace retreat::modules_match {

// A fresh running phase.
[[nodiscard]] gameplay_api::MatchState running_state(const MatchConfig& config, const engine_api::FixedTime& time);
// The finished phase with the winner `board` gives.
[[nodiscard]] gameplay_api::MatchState finished_state(const gameplay_api::Scoreboard& board, const MatchConfig& config,
                                                      const engine_api::FixedTime& time);
// Spawns the match entity with a fresh running phase and a line per player.
void spawn_match(engine_api::World& world, std::span<const gameplay_api::PlayerId> players);
// Every present player, lowest id first.
[[nodiscard]] std::vector<gameplay_api::PlayerId> present_players(engine_api::World& world);
// The match entity, if there is one.
[[nodiscard]] std::optional<engine_api::Entity> find_match(engine_api::World& world);

// The systems of gameplay.match, in this order: a death in the last tick still counts.
void start_with_first_player(engine_api::World& world);
void score_and_advance(engine_api::World& world);
void play_match_sounds(engine_api::World& world);

void register_match_commands(engine_api::App& app);

}  // namespace retreat::modules_match
