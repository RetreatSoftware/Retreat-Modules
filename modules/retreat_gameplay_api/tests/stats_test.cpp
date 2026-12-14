// Replaces the tests of `stats.rs`.
#include "retreat_gameplay_api/stats.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace retreat::gameplay_api {
namespace {

StatRules stat_rules() {
    return StatRules{.base = Stats{5, 5, 5, 5},
                     .per_level = Stats{1, 1, 1, 1},
                     .base_health = 50,
                     .health_per_vitality = 10,
                     .base_stamina = 50,
                     .stamina_per_agility = 5,
                     .base_mana = 20,
                     .mana_per_intelligence = 5,
                     .power_percent_per_point = 2};
}

TEST(StatsRules, LevelsClassGearAndBuffsAddUp) {
    const CharacterStats stats =
        derive_stats(stat_rules(), 10, Stats{2, 0, 0, 1}, Stats{3, 0, 0, 0}, Stats{0, 0, 4, 0});
    // 5 + 9 levels + 2 per level of class x 10 + 3 gear.
    EXPECT_EQ(stats.stats, (Stats{37, 14, 18, 24}));
    EXPECT_EQ(stats.max_health, 50U + 24U * 10U);
    EXPECT_EQ(stats.max_stamina, 50U + 14U * 5U);
    EXPECT_EQ(stats.max_mana, 20U + 18U * 5U);
    EXPECT_EQ(stats.melee_power, 100U + 37U * 2U);
    EXPECT_EQ(scaled_damage(10, stats.melee_power), 17U);
}

TEST(StatsRules, NegativeTotalsStopAtZero) {
    const CharacterStats stats = derive_stats(stat_rules(), 1, Stats{}, Stats{-50, 0, 0, 0}, Stats{});
    EXPECT_EQ(stats.stats.strength, 0);
    EXPECT_EQ(stats.melee_power, 100U);
}

TEST(StatsRules, OnlyStatAffixesCountAsGearStats) {
    GridItem item;
    item.uid = ItemUid{.value = 1};
    item.base = "ring";
    item.rarity = "rare";
    item.affixes = {RolledAffix{.affix = "strength", .value = 4}, RolledAffix{.affix = "speed", .value = 9}};
    item.level_requirement = 1;
    item.quantity = 1;
    const std::vector<GridItem> worn = {item, item};
    EXPECT_EQ(gear_stats(worn), (Stats{8, 0, 0, 0}));
    EXPECT_EQ((Stats{1, 2, 3, 4}).describe(), "STR 1  AGI 2  INT 3  VIT 4");
}

}  // namespace
}  // namespace retreat::gameplay_api
