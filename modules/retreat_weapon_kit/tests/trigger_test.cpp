// Replaces `aiming_points_from_the_eyes_at_the_target` and `the_click_that_takes_the_cursor_does_not_shoot`.
#include "retreat_weapon_kit/trigger.hpp"

#include <gtest/gtest.h>

#include <numbers>

namespace retreat::weapon_kit {
namespace {

using gameplay_api::Vec3;

TEST(WeaponTrigger, AimingPointsFromTheEyesAtTheTarget) {
    const auto aimed = aim_angles(Vec3{}, Vec3{0.0F, 0.0F, -1.0F});
    ASSERT_TRUE(aimed.has_value());
    const gameplay_api::LookAngles ahead = aimed.value_or(gameplay_api::LookAngles{});
    EXPECT_EQ(ahead.yaw, 0.0F);
    EXPECT_EQ(ahead.pitch, 0.0F);
    const auto raised = aim_angles(Vec3{}, Vec3{-1.0F, 1.0F, 0.0F});
    ASSERT_TRUE(raised.has_value());
    const gameplay_api::LookAngles left_up = raised.value_or(gameplay_api::LookAngles{});
    EXPECT_NEAR(left_up.yaw, std::numbers::pi_v<float> / 2.0F, 1.0e-6F);
    EXPECT_NEAR(left_up.pitch, std::numbers::pi_v<float> / 4.0F, 1.0e-6F);
    EXPECT_FALSE(aim_angles(Vec3{1.0F, 1.0F, 1.0F}, Vec3{1.0F, 1.0F, 1.0F}).has_value());
}

TEST(WeaponTrigger, TheClickThatTakesTheCursorDoesNotShoot) {
    TriggerMemory memory;
    // The press that asks for the cursor, held for a while.
    EXPECT_FALSE(memory.fires(true, true));
    EXPECT_FALSE(memory.fires(true, true));
    EXPECT_FALSE(memory.fires(false, true));
    EXPECT_TRUE(memory.fires(true, true));
    // After the cursor was given back, the next click only takes it again.
    EXPECT_FALSE(memory.fires(false, false));
    EXPECT_FALSE(memory.fires(true, true));
    // A game that never captures the cursor shoots at once.
    EXPECT_TRUE(TriggerMemory{}.fires(true, false));
}

}  // namespace
}  // namespace retreat::weapon_kit
