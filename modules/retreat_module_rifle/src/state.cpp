// The systems that advance the rifle's state (port of state.rs).
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_rifle/config.hpp"
#include "retreat_weapon_kit/inventory.hpp"

namespace retreat::modules_rifle {

using gameplay_api::WeaponKind;

// Every player gets a loaded rifle.
void attach_rifles(engine_api::World& world) {
    std::vector<engine_api::Entity> unarmed;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId&) {
            if (!world.has<RifleState>(entity) && !world.has<engine_api::RetiredEntity>(entity)) {
                unarmed.push_back(entity);
            }
        });
    const std::uint32_t magazine = world.resource<RifleConfig>().magazine;
    for (const engine_api::Entity entity : unarmed) {
        world.add<RifleState>(entity);
        world.add<RifleShot>(entity);
        weapon_kit::equip(world, entity, weapon_kit::loaded(WeaponKind::Rifle, magazine));
    }
}

// One tick of cooldown and reload.
void advance_timers(engine_api::World& world) {
    const weapon_kit::WeaponTicks ticks = rifle_ticks(world);
    const auto& catalog = world.resource<gameplay_api::ItemCatalog>();
    world.for_each_named_in_name_order<gameplay_api::Weapons, RifleState>(
        [&](engine_api::Entity entity, gameplay_api::Weapons& weapons, RifleState& rifle) {
            if (world.has<engine_api::RetiredEntity>(entity) || weapons.of(WeaponKind::Rifle) == nullptr) {
                return;
            }
            gameplay_api::WeaponStatus weapon = *weapons.of(WeaponKind::Rifle);
            const auto* health = world.try_get<const gameplay_api::Health>(entity);
            const bool alive = health == nullptr || health->is_alive();
            auto* inventory = world.try_get<gameplay_api::Inventory>(entity);
            gameplay_api::AmmoSource source{.inventory = inventory, .catalog = &catalog, .weapon = WeaponKind::Rifle};
            weapon_kit::advance_weapon(weapon, rifle.cooldown_ticks, ticks, alive, source);
            weapons.put(weapon);
        });
}

// Counts the shots that really hurt someone.
void count_rifle_hits(engine_api::World& world) {
    weapon_kit::count_hits(world, WeaponKind::Rifle, [](const gameplay_api::DamageApplied& applied) {
        return applied.cause == gameplay_api::DamageCause::Hitscan;
    });
}

// A new life starts with a full magazine.
void refill_respawned(engine_api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, gameplay_api::Weapons, RifleState>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, gameplay_api::Weapons& weapons,
                RifleState& rifle) {
                if (world.has<engine_api::RetiredEntity>(entity) || player != message.player) {
                    return;
                }
                if (gameplay_api::WeaponStatus* weapon = weapons.of_mut(WeaponKind::Rifle)) {
                    weapon->ammo = weapon->magazine;
                    weapon->reload_ticks_left = 0;
                    rifle.cooldown_ticks = 0;
                }
            });
    }
}

}  // namespace retreat::modules_rifle
