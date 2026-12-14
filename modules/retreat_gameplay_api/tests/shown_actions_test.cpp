// Replaces the tests of `shown_actions.rs`.
#include "retreat_gameplay_api/shown_actions.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

TEST(ShownActionCounts, AnAttackRisesTheCountAndKeepsItsStyleAndLength) {
    ShownActions shown;
    shown.count_attack(WeaponStyle::TwoHanded, 0.9F);
    EXPECT_EQ(shown.attacks, 1U);
    EXPECT_EQ(shown.attack_style, WeaponStyle::TwoHanded);
    EXPECT_EQ(shown.attack_millis, 900U);
    shown.count_attack(std::nullopt, 0.6F);
    EXPECT_EQ(shown.attacks, 2U);
    EXPECT_EQ(shown.attack_style, std::nullopt);
    EXPECT_EQ(shown.attack_millis, 600U);
}

TEST(ShownActionCounts, AComboStepKeepsItsWindUpAndRecoveryAndAShotClearsThem) {
    ShownActions shown;
    shown.count_combo_attack(WeaponStyle::OneHanded, 2, 0.08F, 0.36F);
    EXPECT_EQ(shown.attacks, 1U);
    EXPECT_EQ(shown.attack_step, 2U);
    EXPECT_EQ(shown.attack_windup_millis, 80U);
    EXPECT_EQ(shown.attack_recover_millis, 360U);
    EXPECT_EQ(shown.attack_millis, 440U);
    shown.count_attack(WeaponStyle::Bow, 0.7F);
    EXPECT_EQ(shown.attack_step, 0U);
    EXPECT_EQ(shown.attack_windup_millis, 0U);
    EXPECT_EQ(shown.attack_recover_millis, 0U);
}

TEST(ShownActionCounts, ChangingAddsTheComponentOnce) {
    engine_api::World world;
    const auto body = world.spawn_named("body");
    ASSERT_TRUE(body.has_value());
    change_shown_actions(world, *body, [](ShownActions& shown) { ++shown.dodges; });
    EXPECT_EQ(world.get<ShownActions>(*body).dodges, 1U);
}

}  // namespace
}  // namespace retreat::gameplay_api
