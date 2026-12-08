//! The melee combo (decided with the user 2026-12-08, "GrandChase-like"). Pure rules, no Bevy
//! systems: [`step_timing`] gives one step's timeline, [`next_step`] says whether a swing may
//! start now and which step it is, [`ComboProgress::advanced`] moves a running step on.
//!
//! A weapon style chains [`MeleeCombo`] steps (the game's number of attack clips of that style).
//! One step:
//! - **wind-up** (the hit lands at its end): the opening step's wind-up is the weapon's (its clip's
//!   hit share of the attack time, the contract's `AttackTiming`); a chained step's is
//!   [`MeleeCombo::chained_windup_percent`] of it (much faster);
//! - **recovery**: the weapon's attack time less the opening wind-up. When the swing button is
//!   pressed or held in time, the next step starts at the end of this short recovery (the **chain
//!   point**) or within [`MeleeCombo::window_seconds`] after it. Otherwise the recovery stretches to
//!   [`MeleeCombo::final_recover_percent`] of itself and the combo ends. The last step always takes
//!   the long recovery, so the long recovery is pushed to the end of a chained combo;
//! - the last step of a combo of 2 or more deals [`MeleeCombo::finisher_damage_percent`];
//! - the swinger cannot move from the step's start to its end (the contract's `AttackSlow` at 0%).
//!
//! Example (the user's): 4 steps, damage 10, wind-up 0.5 then 0.2, recovery 1 s, long 2 s:
//! chained 10-10-10-15, wind-ups 0.5-0.2-0.2-0.2, recoveries 1-1-1-2 s; stopped after the third:
//! 1-1-2 s.

use serde::{Deserialize, Serialize};

/// The combo's numbers (part of `MeleeConfig`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MeleeCombo {
    /// Steps of each melee style: the game's number of attack clips of that style (1: no combo).
    pub bare_hands_steps: u32,
    pub one_handed_steps: u32,
    pub two_handed_steps: u32,
    /// A chained step's wind-up, in percent of the opening wind-up.
    pub chained_windup_percent: u32,
    /// The long recovery (the last step's, or a step not chained), in percent of the short one.
    pub final_recover_percent: u32,
    /// The last step's damage, in percent, when the combo has 2 steps or more.
    pub finisher_damage_percent: u32,
    /// How long after the chain point a swing still chains.
    pub window_seconds: f32,
}

impl Default for MeleeCombo {
    fn default() -> Self {
        Self {
            bare_hands_steps: 1,
            one_handed_steps: 1,
            two_handed_steps: 1,
            chained_windup_percent: 40,
            final_recover_percent: 200,
            finisher_damage_percent: 150,
            window_seconds: 0.2,
        }
    }
}

impl MeleeCombo {
    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, steps) in [
            ("combo.bare_hands_steps", self.bare_hands_steps),
            ("combo.one_handed_steps", self.one_handed_steps),
            ("combo.two_handed_steps", self.two_handed_steps),
        ] {
            if steps == 0 {
                return Err(format!("{field} must be 1 or more (1: no combo)"));
            }
        }
        if self.final_recover_percent < 100 {
            return Err(format!(
                "combo.final_recover_percent must be 100 or more, got {}",
                self.final_recover_percent
            ));
        }
        if !(self.window_seconds.is_finite() && self.window_seconds >= 0.0) {
            return Err(format!(
                "combo.window_seconds must be 0 or more, got {}",
                self.window_seconds
            ));
        }
        Ok(())
    }
}

/// One step's timeline in fixed ticks from its start, and its damage.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct StepTiming {
    /// Ticks to the hit.
    pub windup: u32,
    /// The chain point: the next step may start from here (equal to `ends_at` on the last step).
    pub chain_at: u32,
    /// The last tick the next step may start on.
    pub window_end: u32,
    /// The step and its lock end here when not chained (the long recovery).
    pub ends_at: u32,
    /// Damage in percent of the weapon's.
    pub damage_percent: u32,
}

/// The timeline of step `index` (0 first) of a combo of `steps`, for a weapon whose opening
/// wind-up is `opening_windup` ticks and whose attack takes `attack_ticks`. Pure.
pub fn step_timing(
    combo: &MeleeCombo,
    steps: u32,
    index: u32,
    opening_windup: u32,
    attack_ticks: u32,
    window_ticks: u32,
) -> StepTiming {
    let windup = if index == 0 {
        opening_windup
    } else {
        percent_of(opening_windup, combo.chained_windup_percent)
    };
    let short = attack_ticks.saturating_sub(opening_windup).max(1);
    let long = percent_of(short, combo.final_recover_percent).max(short);
    let last = index + 1 >= steps;
    let damage_percent = if last && steps > 1 {
        combo.finisher_damage_percent
    } else {
        100
    };
    if last {
        let ends_at = windup + long;
        return StepTiming {
            windup,
            chain_at: ends_at,
            window_end: ends_at,
            ends_at,
            damage_percent,
        };
    }
    let chain_at = windup + short;
    let window_end = chain_at + window_ticks;
    StepTiming {
        windup,
        chain_at,
        window_end,
        // The window must close before the step ends, or a late press would start a new combo
        // with the opening wind-up instead of chaining.
        ends_at: (windup + long).max(window_end + 1),
        damage_percent,
    }
}

fn percent_of(ticks: u32, percent: u32) -> u32 {
    ((u64::from(ticks) * u64::from(percent) + 50) / 100) as u32
}

/// The step running on a body (inside the shared `MeleeState`, so it is predicted and rolled
/// back with it).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ComboProgress {
    /// The step running (0 first) and the combo's length.
    pub step: u32,
    pub steps: u32,
    /// Ticks since the step started.
    pub elapsed: u32,
    pub chain_at: u32,
    pub window_end: u32,
    pub ends_at: u32,
}

impl ComboProgress {
    /// Step `step` of `steps` starting now with `timing`.
    pub fn starting(step: u32, steps: u32, timing: &StepTiming) -> Self {
        Self {
            step,
            steps,
            elapsed: 0,
            chain_at: timing.chain_at,
            window_end: timing.window_end,
            ends_at: timing.ends_at,
        }
    }

    /// `ticks` later: `None` once the step has ended (the swinger is free and the combo over).
    pub fn advanced(self, ticks: u32) -> Option<Self> {
        let elapsed = self.elapsed.saturating_add(ticks);
        (elapsed < self.ends_at).then_some(Self { elapsed, ..self })
    }

    /// The step is the combo's last.
    pub fn is_last(&self) -> bool {
        self.step + 1 >= self.steps
    }
}

/// Which step a swing starting now is: 0 with no step running, the next one inside the chain
/// window, `None` otherwise (the weapon is not ready). Pure.
pub fn next_step(progress: Option<&ComboProgress>) -> Option<u32> {
    match progress {
        None => Some(0),
        Some(running)
            if !running.is_last()
                && running.elapsed >= running.chain_at
                && running.elapsed <= running.window_end =>
        {
            Some(running.step + 1)
        }
        Some(_) => None,
    }
}
