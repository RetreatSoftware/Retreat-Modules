// The melee combo (decided with the user 2026-12-08, "GrandChase-like"; port of `combo.rs`). Pure rules, no systems:
// step_timing gives one step's timeline, next_step says whether a swing may start now and which step it is,
// ComboProgress::advanced moves a running step on.
//
// A weapon style chains MeleeCombo steps (the game's number of attack clips of that style). One step:
// - wind-up (the hit lands at its end): the opening step's wind-up is the weapon's (its clip's hit share of the attack
//   time, the contract's AttackTiming); a chained step's is MeleeCombo::chained_windup_percent of it (much faster);
// - recovery: the weapon's attack time less the opening wind-up. When the swing button is pressed or held in time, the
//   next step starts at the end of this short recovery (the chain point) or within MeleeCombo::window_seconds after
//   it. Otherwise the recovery stretches to MeleeCombo::final_recover_percent of itself and the combo ends. The last
//   step always takes the long recovery, so the long recovery is pushed to the end of a chained combo;
// - the last step of a combo of 2 or more deals MeleeCombo::finisher_damage_percent;
// - the swinger cannot move from the step's start to its end (the contract's AttackSlow at 0%).
//
// Example (the user's): 4 steps, damage 10, wind-up 0.5 then 0.2, recovery 1 s, long 2 s: chained 10-10-10-15, wind-ups
// 0.5-0.2-0.2-0.2, recoveries 1-1-1-2 s; stopped after the third: 1-1-2 s.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>

#include "retreat_engine_api/net_state.hpp"

namespace retreat::modules_melee {

// The combo's numbers (part of MeleeConfig).
struct MeleeCombo {
    // Steps of each melee style: the game's number of attack clips of that style (1: no combo).
    std::uint32_t bare_hands_steps = 1;
    std::uint32_t one_handed_steps = 1;
    std::uint32_t two_handed_steps = 1;
    // A chained step's wind-up, in percent of the opening wind-up.
    std::uint32_t chained_windup_percent = 40;
    // The long recovery (the last step's, or a step not chained), in percent of the short one.
    std::uint32_t final_recover_percent = 200;
    // The last step's damage, in percent, when the combo has 2 steps or more.
    std::uint32_t finisher_damage_percent = 150;
    // How long after the chain point a swing still chains.
    float window_seconds = 0.2F;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
    [[nodiscard]] bool operator==(const MeleeCombo&) const = default;
};

// One step's timeline in fixed ticks from its start, and its damage.
struct StepTiming {
    // Ticks to the hit.
    std::uint32_t windup = 0;
    // The chain point: the next step may start from here (equal to `ends_at` on the last step).
    std::uint32_t chain_at = 0;
    // The last tick the next step may start on.
    std::uint32_t window_end = 0;
    // The step and its lock end here when not chained (the long recovery).
    std::uint32_t ends_at = 0;
    // Damage in percent of the weapon's.
    std::uint32_t damage_percent = 0;
    [[nodiscard]] bool operator==(const StepTiming&) const = default;
};

// The timeline of step `index` (0 first) of a combo of `steps`, for a weapon whose opening wind-up is
// `opening_windup` ticks and whose attack takes `attack_ticks`.
[[nodiscard]] StepTiming step_timing(const MeleeCombo& combo, std::uint32_t steps, std::uint32_t index,
                                     std::uint32_t opening_windup, std::uint32_t attack_ticks,
                                     std::uint32_t window_ticks);

// The step running on a body (inside the shared MeleeState, so it is predicted and rolled back with it).
struct ComboProgress {
    // The step running (0 first) and the combo's length.
    std::uint32_t step = 0;
    std::uint32_t steps = 0;
    // Ticks since the step started.
    std::uint32_t elapsed = 0;
    std::uint32_t chain_at = 0;
    std::uint32_t window_end = 0;
    std::uint32_t ends_at = 0;

    // Step `step` of `steps` starting now with `timing`.
    [[nodiscard]] static ComboProgress starting(std::uint32_t step, std::uint32_t steps, const StepTiming& timing);
    // `ticks` later: empty once the step has ended (the swinger is free and the combo over).
    [[nodiscard]] std::optional<ComboProgress> advanced(std::uint32_t ticks) const;
    // The step is the combo's last.
    [[nodiscard]] bool is_last() const {
        return step + 1 >= steps;
    }

    static void net_fields(auto& self, auto&& field) {
        field("step", self.step);
        field("steps", self.steps);
        field("elapsed", self.elapsed);
        field("chain_at", self.chain_at);
        field("window_end", self.window_end);
        field("ends_at", self.ends_at);
    }
    [[nodiscard]] bool operator==(const ComboProgress&) const = default;
};

// Which step a swing starting now is: 0 with no step running, the next one inside the chain window, empty otherwise
// (the weapon is not ready).
[[nodiscard]] std::optional<std::uint32_t> next_step(const std::optional<ComboProgress>& progress);

}  // namespace retreat::modules_melee
