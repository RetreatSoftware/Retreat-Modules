// The order of gameplay within one fixed tick (port of `schedule.rs`): sets of FixedUpdate, in this order, all after
// the tick's commands and input (`input.actions`). A module puts a system in one with
// `system_desc("x.y", &fn, {}, {}, {std::string(gameplay_act_set)})`.
#pragma once

#include <array>
#include <string_view>

namespace retreat::gameplay_api {

// Players act: weapons and hazards write DamageRequested.
inline constexpr std::string_view gameplay_act_set = "gameplay.act";
// Health applies damage, runs respawn timers; writes DamageApplied, PlayerDied and PlayerRespawned.
inline constexpr std::string_view gameplay_damage_set = "gameplay.damage";
// Deaths turn into rewards: experience (XpAwarded) and loot (crawler).
inline constexpr std::string_view gameplay_rewards_set = "gameplay.rewards";
// Things in the world are picked up: they write GrantRequested.
inline constexpr std::string_view gameplay_pickup_set = "gameplay.pickup";
// Inventories take in grants and lose their items to deaths; writes ItemsLost.
inline constexpr std::string_view gameplay_items_set = "gameplay.items";
// Progression takes in this tick's experience (crawler).
inline constexpr std::string_view gameplay_progress_set = "gameplay.progress";
// What was lost appears in the world.
inline constexpr std::string_view gameplay_drops_set = "gameplay.drops";
// The match counts deaths and time; writes MatchEnded and MatchRestarted.
inline constexpr std::string_view gameplay_match_set = "gameplay.match";
// Modules with per-match state react to MatchRestarted (health respawns everyone and writes PlayerRespawned).
inline constexpr std::string_view gameplay_restart_set = "gameplay.restart";
// Modules with per-life state react to PlayerRespawned.
inline constexpr std::string_view gameplay_respawned_set = "gameplay.respawned";

inline constexpr std::array<std::string_view, 10> gameplay_sets = {
    gameplay_act_set,      gameplay_damage_set, gameplay_rewards_set, gameplay_pickup_set,  gameplay_items_set,
    gameplay_progress_set, gameplay_drops_set,  gameplay_match_set,   gameplay_restart_set, gameplay_respawned_set};

// The system (FixedLast) that clears every registered message type (messages.hpp).
inline constexpr std::string_view gameplay_clear_messages_system = "gameplay.clear_messages";

}  // namespace retreat::gameplay_api
