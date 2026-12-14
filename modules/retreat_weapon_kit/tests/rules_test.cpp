// Replaces the Rust tests of crates/retreat_weapon_kit/tests/weapon_kit/main.rs about the rules.
#include "retreat_weapon_kit/rules.hpp"

#include <gtest/gtest.h>

#include "retreat_weapon_kit/inventory.hpp"

namespace retreat::weapon_kit {
namespace {

using gameplay_api::AmmoSource;
using gameplay_api::ItemCatalog;
using gameplay_api::WeaponKind;

constexpr WeaponTicks ticks{.fire_interval = 10, .reload = 20};

AmmoSource unlimited(const ItemCatalog& catalog) {
    return AmmoSource{.inventory = nullptr, .catalog = &catalog, .weapon = WeaponKind::Rifle};
}

TEST(WeaponRules, SecondsBecomeAtLeastOneTick) {
    const WeaponTicks made = WeaponTicks::of(0.15F, 0.0F, engine_api::default_fixed_timestep_ns);
    EXPECT_EQ(made.fire_interval, 10U);
    EXPECT_EQ(made.reload, 1U);
}

TEST(WeaponRules, AShotNeedsARoundAndAFinishedCooldown) {
    const ItemCatalog catalog;
    AmmoSource source = unlimited(catalog);
    auto weapon = loaded(WeaponKind::Rifle, 2);
    std::uint32_t cooldown = 0;
    EXPECT_TRUE(try_fire(weapon, cooldown, ticks, source));
    EXPECT_EQ(weapon.ammo, 1U);
    EXPECT_EQ(cooldown, 10U);
    EXPECT_FALSE(try_fire(weapon, cooldown, ticks, source));
    // A late input a few ticks early is accepted and the wait is added to the next one.
    cooldown = late_input_tolerance_ticks;
    EXPECT_TRUE(try_fire(weapon, cooldown, ticks, source));
    EXPECT_EQ(cooldown, late_input_tolerance_ticks + 10);
    cooldown = 0;
    EXPECT_FALSE(try_fire(weapon, cooldown, ticks, source)) << "empty";
}

TEST(WeaponRules, AnEmptyWeaponReloadsByItselfUnlessItsOwnerIsDead) {
    const ItemCatalog catalog;
    AmmoSource source = unlimited(catalog);
    auto weapon = loaded(WeaponKind::Launcher, 4);
    weapon.ammo = 0;
    std::uint32_t cooldown = 2;
    advance_weapon(weapon, cooldown, ticks, false, source);
    EXPECT_EQ(weapon.reload_ticks_left, 0U);
    EXPECT_EQ(cooldown, 1U);
    for (std::uint32_t tick = 0; tick <= ticks.reload; ++tick) {
        advance_weapon(weapon, cooldown, ticks, true, source);
    }
    EXPECT_EQ(weapon.ammo, 4U);
    EXPECT_EQ(weapon.reload_ticks_left, 0U);
    EXPECT_EQ(cooldown, 0U);
}

TEST(WeaponRules, ThisMachineSendsAShotOnlyWhenTheCommandWillFindItReady) {
    auto weapon = loaded(WeaponKind::Rifle, 2);
    EXPECT_TRUE(ready_to_send(weapon, 1, 1, std::nullopt));
    EXPECT_FALSE(ready_to_send(weapon, 1, 0, std::nullopt));
    weapon.ammo = 0;
    weapon.reload_ticks_left = 1;
    EXPECT_TRUE(ready_to_send(weapon, 0, 1, std::nullopt));
    EXPECT_FALSE(ready_to_send(weapon, 0, 0, std::nullopt));
}

TEST(WeaponRules, AReloadTakesFromTheReserveWhatThereIsAndStopsWhenItIsEmpty) {
    const gameplay_api::ItemDefinition rounds{.id = {.value = "rounds"},
                                              .name = "Rounds",
                                              .kind = gameplay_api::ItemKind::ammo(WeaponKind::Rifle),
                                              .max_count = 90};
    const ItemCatalog catalog{.items = {rounds}};
    gameplay_api::Inventory inventory(1);
    inventory.add(rounds, 3);
    AmmoSource source{.inventory = &inventory, .catalog = &catalog, .weapon = WeaponKind::Rifle};
    auto weapon = loaded(WeaponKind::Rifle, 30);
    weapon.ammo = 0;
    std::uint32_t cooldown = 0;
    for (std::uint32_t tick = 0; tick <= ticks.reload; ++tick) {
        advance_weapon(weapon, cooldown, ticks, true, source);
    }
    EXPECT_EQ(weapon.ammo, 3U);
    EXPECT_EQ(source.reserve(), 0U);
    EXPECT_FALSE(try_reload(weapon, ticks, source.reserve()));
    weapon.ammo = 0;
    advance_weapon(weapon, cooldown, ticks, true, source);
    EXPECT_EQ(weapon.reload_ticks_left, 0U);
    EXPECT_FALSE(ready_to_send(weapon, 0, 1, source.reserve()));
    EXPECT_FALSE(try_fire(weapon, cooldown, ticks, source));
}

}  // namespace
}  // namespace retreat::weapon_kit
