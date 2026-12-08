//! The combo's pure rules (`src/combo.rs`).

use retreat_module_melee::combo::*;

/// The user's example in tenths of a second as ticks: wind-up 5, attack 15 (recovery 10).
fn example() -> MeleeCombo {
    MeleeCombo {
        bare_hands_steps: 4,
        ..MeleeCombo::default()
    }
}

#[test]
fn the_users_example_chained_four_times() {
    let combo = example();
    let steps: Vec<StepTiming> = (0..4)
        .map(|i| step_timing(&combo, 4, i, 5, 15, 2))
        .collect();
    let windups: Vec<u32> = steps.iter().map(|s| s.windup).collect();
    assert_eq!(windups, [5, 2, 2, 2], "0.5-0.2-0.2-0.2");
    let recoveries: Vec<u32> = steps[..3].iter().map(|s| s.chain_at - s.windup).collect();
    assert_eq!(recoveries, [10, 10, 10], "chained: the short recovery");
    assert_eq!(
        steps[3].ends_at - steps[3].windup,
        20,
        "the last: the long one"
    );
    let damage: Vec<u32> = steps.iter().map(|s| 10 * s.damage_percent / 100).collect();
    assert_eq!(damage, [10, 10, 10, 15]);
}

#[test]
fn a_step_not_chained_ends_after_the_long_recovery() {
    let third = step_timing(&example(), 4, 2, 5, 15, 2);
    assert_eq!(
        third.ends_at - third.windup,
        20,
        "1-1-2 s when not pressed at the 3rd"
    );
    assert!(third.window_end < third.ends_at);
}

#[test]
fn without_a_combo_every_swing_takes_the_long_recovery_and_no_bonus() {
    let only = step_timing(&MeleeCombo::default(), 1, 0, 5, 15, 2);
    assert_eq!(
        (only.windup, only.ends_at, only.damage_percent),
        (5, 25, 100)
    );
}

#[test]
fn a_swing_chains_only_inside_the_window() {
    let combo = example();
    let timing = step_timing(&combo, 4, 0, 5, 15, 2);
    let mut progress = Some(ComboProgress::starting(0, 4, &timing));
    let mut chained_at = Vec::new();
    let mut opens_at = None;
    for tick in 0..40 {
        match next_step(progress.as_ref()) {
            Some(1) => chained_at.push(tick),
            Some(0) if opens_at.is_none() => opens_at = Some(tick),
            _ => {}
        }
        progress = progress.and_then(|p| p.advanced(1));
    }
    assert_eq!(chained_at, [15, 16, 17], "chain point 15, window 2 ticks");
    assert_eq!(opens_at, Some(25), "free again after the long recovery");
}

#[test]
fn the_last_step_never_chains() {
    let combo = example();
    let timing = step_timing(&combo, 4, 3, 5, 15, 2);
    let mut progress = Some(ComboProgress::starting(3, 4, &timing));
    for _ in 0..timing.ends_at {
        assert_eq!(next_step(progress.as_ref()), None);
        progress = progress.and_then(|p| p.advanced(1));
    }
    assert_eq!(
        next_step(progress.as_ref()),
        Some(0),
        "a new combo after it"
    );
}

#[test]
fn a_window_longer_than_the_long_recovery_still_closes_before_the_step_ends() {
    let combo = MeleeCombo {
        final_recover_percent: 100,
        ..example()
    };
    let timing = step_timing(&combo, 4, 0, 5, 15, 4);
    assert!(timing.window_end < timing.ends_at);
}

#[test]
fn validate_names_the_field() {
    let wrong = MeleeCombo {
        one_handed_steps: 0,
        ..MeleeCombo::default()
    };
    assert!(wrong.validate().unwrap_err().contains("one_handed_steps"));
}
