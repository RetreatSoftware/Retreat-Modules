// The combo's pure rules (port of tests/melee/combo.rs).
#include "retreat_module_melee/combo.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <vector>

namespace retreat::modules_melee {
namespace {

// The user's example in tenths of a second as ticks: wind-up 5, attack 15 (recovery 10).
MeleeCombo example() {
    MeleeCombo combo;
    combo.bare_hands_steps = 4;
    return combo;
}

// Replaces `the_users_example_chained_four_times`.
TEST(MeleeCombo, TheUsersExampleChainedFourTimes) {
    const MeleeCombo combo = example();
    std::vector<StepTiming> steps;
    steps.reserve(4);
    for (std::uint32_t index = 0; index < 4; ++index) {
        steps.push_back(step_timing(combo, 4, index, 5, 15, 2));
    }
    std::vector<std::uint32_t> windups;
    std::vector<std::uint32_t> damage;
    for (const StepTiming& step : steps) {
        windups.push_back(step.windup);
        damage.push_back(10 * step.damage_percent / 100);
    }
    EXPECT_EQ(windups, (std::vector<std::uint32_t>{5, 2, 2, 2})) << "0.5-0.2-0.2-0.2";
    for (std::size_t index = 0; index < 3; ++index) {
        EXPECT_EQ(steps[index].chain_at - steps[index].windup, 10U) << "chained: the short recovery";
    }
    EXPECT_EQ(steps[3].ends_at - steps[3].windup, 20U) << "the last: the long one";
    EXPECT_EQ(damage, (std::vector<std::uint32_t>{10, 10, 10, 15}));
}

// Replaces `a_step_not_chained_ends_after_the_long_recovery`.
TEST(MeleeCombo, AStepNotChainedEndsAfterTheLongRecovery) {
    const StepTiming third = step_timing(example(), 4, 2, 5, 15, 2);
    EXPECT_EQ(third.ends_at - third.windup, 20U) << "1-1-2 s when not pressed at the 3rd";
    EXPECT_LT(third.window_end, third.ends_at);
}

// Replaces `without_a_combo_every_swing_takes_the_long_recovery_and_no_bonus`.
TEST(MeleeCombo, WithoutAComboEverySwingTakesTheLongRecoveryAndNoBonus) {
    const StepTiming only = step_timing(MeleeCombo{}, 1, 0, 5, 15, 2);
    EXPECT_EQ(only.windup, 5U);
    EXPECT_EQ(only.ends_at, 25U);
    EXPECT_EQ(only.damage_percent, 100U);
}

// Replaces `a_swing_chains_only_inside_the_window`.
TEST(MeleeCombo, ASwingChainsOnlyInsideTheWindow) {
    const StepTiming timing = step_timing(example(), 4, 0, 5, 15, 2);
    std::optional<ComboProgress> progress = ComboProgress::starting(0, 4, timing);
    std::vector<int> chained_at;
    std::optional<int> opens_at;
    for (int tick = 0; tick < 40; ++tick) {
        const auto next = next_step(progress);
        if (next == 1U) {
            chained_at.push_back(tick);
        } else if (next == 0U && !opens_at.has_value()) {
            opens_at = tick;
        }
        if (progress.has_value()) {
            progress = progress->advanced(1);
        }
    }
    EXPECT_EQ(chained_at, (std::vector<int>{15, 16, 17})) << "chain point 15, window 2 ticks";
    EXPECT_EQ(opens_at, std::optional<int>(25)) << "free again after the long recovery";
}

// Replaces `the_last_step_never_chains`.
TEST(MeleeCombo, TheLastStepNeverChains) {
    const StepTiming timing = step_timing(example(), 4, 3, 5, 15, 2);
    std::optional<ComboProgress> progress = ComboProgress::starting(3, 4, timing);
    for (std::uint32_t tick = 0; tick < timing.ends_at; ++tick) {
        EXPECT_FALSE(next_step(progress).has_value());
        progress = progress.has_value() ? progress->advanced(1) : std::nullopt;
    }
    EXPECT_EQ(next_step(progress), std::optional<std::uint32_t>(0)) << "a new combo after it";
}

// Replaces `a_window_longer_than_the_long_recovery_still_closes_before_the_step_ends`.
TEST(MeleeCombo, AWindowLongerThanTheLongRecoveryStillClosesBeforeTheStepEnds) {
    MeleeCombo combo = example();
    combo.final_recover_percent = 100;
    const StepTiming timing = step_timing(combo, 4, 0, 5, 15, 4);
    EXPECT_LT(timing.window_end, timing.ends_at);
}

// Replaces `validate_names_the_field`.
TEST(MeleeCombo, ValidateNamesTheField) {
    MeleeCombo wrong;
    wrong.one_handed_steps = 0;
    const auto checked = wrong.validate();
    ASSERT_FALSE(checked.has_value());
    EXPECT_NE(checked.error().find("one_handed_steps"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_melee
