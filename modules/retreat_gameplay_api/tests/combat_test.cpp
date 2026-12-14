// Replaces the tests of `combat.rs`.
#include "retreat_gameplay_api/combat.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

AreaRules area_rules(bool safe, bool pvp) {
    return AreaRules{.safe = safe, .pvp = pvp, .tier = 1, .max_entry_level = {}};
}

TEST(Combat, WhoMayHurtWhom) {
    const CombatFaction player = CombatFaction::player();
    const CombatFaction monster = CombatFaction::monster();
    const AreaRules dungeon = area_rules(false, true);
    const AreaRules calm = area_rules(false, false);
    const AreaRules city = area_rules(true, false);
    EXPECT_TRUE(can_harm(player, monster, &dungeon, false));
    EXPECT_TRUE(can_harm(monster, player, &calm, false));
    EXPECT_TRUE(can_harm(player, player, &dungeon, false));
    EXPECT_FALSE(can_harm(player, player, &calm, false));
    EXPECT_FALSE(can_harm(monster, monster, &dungeon, false));
    EXPECT_FALSE(can_harm(player, monster, &city, false));
    EXPECT_FALSE(can_harm(std::nullopt, player, &city, false));
    EXPECT_TRUE(can_harm(player, player, nullptr, false));
    EXPECT_FALSE(can_harm(player, player, &dungeon, true));
    EXPECT_TRUE(can_harm(player, monster, &dungeon, false));
}

TEST(Combat, AGuardBlocksOnlyTheFront) {
    const Guard guard{.raised = true, .arc_degrees = 120.0F, .stamina_per_block = 5};
    // Yaw 0 looks along -Z.
    EXPECT_TRUE(guard_blocks(guard, Vec3{}, 0.0F, Vec3{0.0F, 0.0F, -3.0F}));
    EXPECT_TRUE(guard_blocks(guard, Vec3{}, 0.0F, Vec3{1.5F, 1.0F, -2.0F}));
    EXPECT_FALSE(guard_blocks(guard, Vec3{}, 0.0F, Vec3{3.0F, 0.0F, 0.5F}));
    EXPECT_FALSE(guard_blocks(guard, Vec3{}, 0.0F, Vec3{0.0F, 0.0F, 3.0F}));
    Guard lowered = guard;
    lowered.raised = false;
    EXPECT_FALSE(guard_blocks(lowered, Vec3{}, 0.0F, Vec3{0.0F, 0.0F, -3.0F}));
}

TEST(Combat, PoolsSpendOnlyWhatTheyHaveAndKeepTheirGapOnNewMaximums) {
    Vitals vitals = Vitals::full(100, 50);
    EXPECT_TRUE(vitals.try_spend_stamina(30 * milli, 10));
    EXPECT_EQ(vitals.stamina(), 70U);
    EXPECT_EQ(vitals.stamina_rest_ticks, 10U);
    EXPECT_FALSE(vitals.try_spend_stamina(80 * milli, 10));
    EXPECT_EQ(vitals.stamina(), 70U);
    EXPECT_TRUE(vitals.try_spend_mana(50 * milli));
    EXPECT_FALSE(vitals.try_spend_mana(1));
    vitals.set_maximums(120, 60);
    EXPECT_EQ(vitals.stamina(), 90U);
    EXPECT_EQ(vitals.mana(), 10U);
    vitals.set_maximums(20, 5);
    EXPECT_EQ(vitals.stamina(), 0U);
    EXPECT_EQ(vitals.mana(), 0U);
    EXPECT_FALSE(vitals.drain_stamina(5, 1));
}

}  // namespace
}  // namespace retreat::gameplay_api
