#include "retreat_weapon_kit/inventory.hpp"

#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::weapon_kit {

gameplay_api::WeaponStatus loaded(gameplay_api::WeaponKind kind, std::uint32_t magazine) {
    return gameplay_api::WeaponStatus{
        .kind = kind, .ammo = magazine, .magazine = magazine, .reload_ticks_left = 0, .hits_landed = 0};
}

void equip(engine_api::World& world, engine_api::Entity player, const gameplay_api::WeaponStatus& status) {
    const auto* current = world.try_get<const gameplay_api::Weapons>(player);
    gameplay_api::Weapons weapons = current != nullptr ? *current : gameplay_api::Weapons{};
    weapons.put(status);
    world.add<gameplay_api::Weapons>(player, weapons);
}

void count_hits(engine_api::World& world, gameplay_api::WeaponKind kind,
                bool (*counts)(const gameplay_api::DamageApplied&)) {
    for (const gameplay_api::DamageApplied& applied : gameplay_api::read_messages<gameplay_api::DamageApplied>(world)) {
        if (!counts(applied) || applied.amount == 0) {
            continue;
        }
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, gameplay_api::Weapons>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, gameplay_api::Weapons& weapons) {
                if (world.has<engine_api::RetiredEntity>(entity) || applied.attacker != player ||
                    applied.target == player) {
                    return;
                }
                if (gameplay_api::WeaponStatus* weapon = weapons.of_mut(kind)) {
                    ++weapon->hits_landed;
                }
            });
    }
}

}  // namespace retreat::weapon_kit
