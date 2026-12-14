// Replaces `two_weapons_equipped_in_one_tick_both_stay_in_a_fixed_order`.
#include "retreat_weapon_kit/inventory.hpp"

#include <gtest/gtest.h>

#include "retreat_gameplay_api/player.hpp"

namespace retreat::weapon_kit {
namespace {

TEST(WeaponInventory, TwoWeaponsEquippedBothStayInAFixedOrder) {
    engine_api::World world;
    const auto player = world.spawn_named("player_0");
    ASSERT_TRUE(player.has_value());
    equip(world, *player, loaded(gameplay_api::WeaponKind::Launcher, 4));
    equip(world, *player, loaded(gameplay_api::WeaponKind::Rifle, 30));
    const auto& weapons = world.get<gameplay_api::Weapons>(*player).all();
    ASSERT_EQ(weapons.size(), 2U);
    EXPECT_EQ(weapons[0].kind, gameplay_api::WeaponKind::Rifle);
    EXPECT_EQ(weapons[1].kind, gameplay_api::WeaponKind::Launcher);
}

}  // namespace
}  // namespace retreat::weapon_kit
