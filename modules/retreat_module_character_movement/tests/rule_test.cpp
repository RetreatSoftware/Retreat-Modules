// Replaces the tests of `tests/character_movement/rule.rs` (step_movement) and the unit test
// `a_dodge_is_shown_relative_to_the_look` of `simulate.rs`.
#include <gtest/gtest.h>

#include <cmath>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_module_character_movement/motion.hpp"

namespace retreat::modules_character_movement {
namespace {

using gameplay_api::Vec2;
using gameplay_api::Vec3;

constexpr engine_api::DurationNs tick_ns = engine_api::default_fixed_timestep_ns;
constexpr float tick_seconds = 1.0F / 64.0F;

// A character on flat ground or in the air, with the body doing exactly what it is told.
struct Body {
    MovementState state{};
    Vec3 velocity{};
    float height = 0.0F;

    Vec3 tick(PlayerInput input, bool can_act = true, std::uint32_t speed_percent = 100) {
        state.input = input;
        const MovementStep step{.velocity = velocity,
                                .grounded = height <= 0.0F && velocity.y <= 0.0F,
                                .yaw = 0.0F,
                                .can_act = can_act,
                                .can_sprint = true,
                                .can_dash = true,
                                .speed_percent = speed_percent,
                                .tick = tick_ns};
        velocity = step_movement(state, step, MovementConfig{});
        height = std::fmax(height + (velocity.y * tick_seconds), 0.0F);
        return velocity;
    }
    Vec3 run(PlayerInput input, int ticks) {
        Vec3 last{};
        for (int i = 0; i < ticks; ++i) {
            last = tick(input);
        }
        return last;
    }
};

const PlayerInput forward{.advance = 1.0F};
const PlayerInput jump{.jump = true};
const PlayerInput dash{.dash = true};

TEST(StepMovement, WalkingAndSprintingReachTheirSpeedsAndStoppingStops) {
    Body body;
    const Vec3 walk = body.run(forward, 64);
    EXPECT_NEAR(walk.x, 0.0F, 1.0e-3F);
    EXPECT_NEAR(walk.z, -6.0F, 1.0e-3F);
    const Vec3 sprint = body.run({.advance = 1.0F, .sprint = true}, 64);
    EXPECT_NEAR(sprint.z, -9.0F, 1.0e-3F);
    EXPECT_EQ(body.run({}, 64), Vec3{});
}

TEST(StepMovement, DiagonalsAreNotFasterAndRightIsPlusX) {
    Body body;
    const Vec3 diagonal = body.run({.strafe = 1.0F, .advance = 1.0F}, 64);
    EXPECT_NEAR(std::hypot(diagonal.x, diagonal.z), 6.0F, 1.0e-3F);
    EXPECT_GT(diagonal.x, 0.0F);
    EXPECT_LT(diagonal.z, 0.0F);
}

TEST(StepMovement, AJumpReachesAboutItsHeightAndNeedsANewPress) {
    Body body;
    float apex = 0.0F;
    for (int i = 0; i < 128; ++i) {
        body.tick(jump);
        apex = std::fmax(apex, body.height);
    }
    EXPECT_NEAR(apex, 1.5F, 0.1F);
    // Held through the landing: still on the ground.
    EXPECT_TRUE(body.state.grounded);
    EXPECT_EQ(body.height, 0.0F);
    body.tick({});
    EXPECT_GT(body.tick(jump).y, 7.0F);
    EXPECT_FALSE(body.state.grounded);
}

TEST(StepMovement, AirControlAddsLittleSpeed) {
    Body body;
    body.height = 10.0F;
    const Vec3 drift = body.run(forward, 20);
    EXPECT_NEAR(drift.z, -1.0F, 1.0e-3F);
    EXPECT_LT(drift.y, -5.0F);
    body.height = 1000.0F;
    EXPECT_EQ(body.run(forward, 200).y, -25.0F) << "falling has a top speed";
}

TEST(StepMovement, ADashCoversItsDistanceThenWaitsForTheCooldown) {
    Body body;
    float distance = 0.0F;
    for (int i = 0; i < 10; ++i) {
        distance += -body.tick(dash).z * tick_seconds;
    }
    // 9 ticks at 18 m/s (the 10th tick of 0.15 s ends it at the walking speed, here zero).
    EXPECT_NEAR(distance, 18.0F * 9.0F / 64.0F, 1.0e-3F);
    body.run({}, 5);
    EXPECT_EQ(body.tick(dash), Vec3{}) << "cooling down";
    body.run({}, 192);
    EXPECT_LT(body.tick(dash).z, -17.0F);
}

TEST(StepMovement, OneDashPerTimeInTheAir) {
    Body body;
    body.height = 1000.0F;
    EXPECT_LT(body.tick(dash).z, -17.0F);
    body.run({}, 250);
    EXPECT_GT(body.tick(dash).z, -17.0F) << "already used in this fall";
    body.height = 0.0F;
    body.run({}, 200);
    EXPECT_LT(body.tick(dash).z, -17.0F);
}

TEST(StepMovement, TheDeadCannotSteerJumpOrDash) {
    Body body;
    EXPECT_EQ(body.tick({.advance = 1.0F, .sprint = true, .jump = true, .dash = true}, false), Vec3{});
}

TEST(StepMovement, EveryJumpAndDashIsCountedOnce) {
    Body body;
    body.run(jump, 3);
    EXPECT_EQ(body.state.jumps, 1U);
    EXPECT_EQ(body.state.dashes, 0U);
    body.run({}, 64);
    body.run(dash, 3);
    EXPECT_EQ(body.state.jumps, 1U);
    EXPECT_EQ(body.state.dashes, 1U);
}

TEST(StepMovement, ASlowedCharacterWalksAtItsPercentAndCannotSprint) {
    Body body;
    Vec3 velocity{};
    for (int i = 0; i < 200; ++i) {
        velocity = body.tick({.advance = 1.0F, .sprint = true}, true, 50);
    }
    EXPECT_NEAR(std::hypot(velocity.x, velocity.z), MovementConfig{}.walk_speed * 0.5F, 0.01F);
}

TEST(StepMovement, AnAttackAtZeroPercentHoldsARunningCharacterStillAtOnce) {
    Body body;
    body.run(forward, 64);
    EXPECT_EQ(body.tick({.advance = 1.0F, .jump = true, .dash = true}, true, 0), Vec3{})
        << "no slide, no jump, no dash";
    EXPECT_EQ(body.state.jumps, 0U);
    EXPECT_EQ(body.state.dashes, 0U);
}

TEST(StepMovement, ACharacterHeldStillInTheAirStillFalls) {
    Body body;
    body.height = 2.0F;
    const Vec3 held = body.tick(forward, true, 0);
    EXPECT_EQ(held.x, 0.0F);
    EXPECT_EQ(held.z, 0.0F);
    EXPECT_LT(held.y, 0.0F);
}

TEST(StepMovement, ADodgeIsShownRelativeToTheLook) {
    // Looking along -Z (yaw 0): -Z is forward, +X is right.
    const Vec2 ahead = dodge_relative_to_look({0.0F, -1.0F}, 0.0F);
    EXPECT_NEAR(ahead.x, 0.0F, 1.0e-6F);
    EXPECT_NEAR(ahead.y, 1.0F, 1.0e-6F);
    const Vec2 right = dodge_relative_to_look({1.0F, 0.0F}, 0.0F);
    EXPECT_NEAR(right.x, 1.0F, 1.0e-6F);
    EXPECT_NEAR(right.y, 0.0F, 1.0e-6F);
    // Turned a quarter left (yaw pi/2 looks along -X): a dash along -X is forward.
    const Vec2 turned = dodge_relative_to_look({-1.0F, 0.0F}, coresdk_math::half_pi);
    EXPECT_NEAR(turned.x, 0.0F, 1.0e-5F);
    EXPECT_NEAR(turned.y, 1.0F, 1.0e-5F);
}

}  // namespace
}  // namespace retreat::modules_character_movement
