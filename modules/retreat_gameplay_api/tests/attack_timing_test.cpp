// Replaces the tests of `attack_timing.rs`.
#include "retreat_gameplay_api/attack_timing.hpp"

#include <gtest/gtest.h>

#include <utility>

namespace retreat::gameplay_api {
namespace {

constexpr engine_api::DurationNs tick = engine_api::default_fixed_timestep_ns;

TEST(AttackTimingRules, TheDelayIsTheHitShareOfTheAttackTimeInTicks) {
    AttackTiming timing;
    timing.one_handed = 0.353F;
    timing.two_handed = 0.45F;
    timing.cast_seconds = 0.35F;
    // 0.353 x 0.55 s = 0.194 s = 12.4 ticks: 13.
    EXPECT_EQ(timing.weapon_delay_ticks(WeaponStyle::OneHanded, 0.55F, tick), 13U);
    EXPECT_EQ(timing.weapon_delay_ticks(WeaponStyle::TwoHanded, 1.0F, tick), 29U);
    EXPECT_EQ(timing.ability_delay_ticks(AbilityLook::Cast, tick), 23U);
    EXPECT_EQ(AttackTiming{}.weapon_delay_ticks(std::nullopt, 0.6F, tick), 0U);
    AttackTiming whole;
    whole.bow = 1.0F;
    EXPECT_FALSE(whole.validate().has_value());
}

TEST(AttackTimingRules, APendingHitLandsAfterItsDelayAndMovesTheViewOn) {
    PendingHit hit{
        .ticks_left = 2, .delay_ticks = 2, .yaw = 0.0F, .pitch = 0.0F, .view_tick = 100.0, .input_tick = 7, .owner = 3};
    EXPECT_FALSE(hit.tick());
    EXPECT_FALSE(hit.tick());
    EXPECT_TRUE(hit.tick());
    EXPECT_EQ(hit.hit_view_tick(), 102.0);
    PendingHit present = hit;
    present.view_tick = 0.0;
    EXPECT_EQ(present.hit_view_tick(), 0.0);
}

TEST(AttackTimingRules, AHitRunsAsTheOwnersInputAtItsHitTick) {
    engine_api::World world;
    world.insert_resource(engine_api::NetCommandSender{});
    const PendingHit hit{
        .ticks_left = 0, .delay_ticks = 5, .yaw = 0.0F, .pitch = 0.0F, .view_tick = 0.0, .input_tick = 40, .owner = 2};
    const auto seen = as_hit_input(world, hit, [](engine_api::World& inner) {
        return std::pair(inner.resource<engine_api::NetCommandSender>().client_id,
                         inner.resource<engine_api::NetInputTick>().tick);
    });
    EXPECT_EQ(seen.first, std::optional<std::uint32_t>(2));
    EXPECT_EQ(seen.second, 45U);
    EXPECT_FALSE(world.resource<engine_api::NetCommandSender>().client_id.has_value());
    EXPECT_EQ(world.resource<engine_api::NetInputTick>().tick, 0U);
}

}  // namespace
}  // namespace retreat::gameplay_api
