// A weapon's entry in the contract's Weapons (one component per player, shared by all weapons; port of
// `inventory.rs`).
#pragma once

#include <cstdint>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::weapon_kit {

// A full weapon that never hit anything.
[[nodiscard]] gameplay_api::WeaponStatus loaded(gameplay_api::WeaponKind kind, std::uint32_t magazine);

// Gives the player the weapon, keeping the ones already there. Adds a component: do not call it while iterating
// Weapons (collect the players first). Rust queued this; here it happens at once.
void equip(engine_api::World& world, engine_api::Entity player, const gameplay_api::WeaponStatus& status);

// Raises `hits_landed` of the attacker's weapon for every damage of this tick that `counts` picks and that really hurt
// another player. Call it after the damage set.
void count_hits(engine_api::World& world, gameplay_api::WeaponKind kind,
                bool (*counts)(const gameplay_api::DamageApplied&));

}  // namespace retreat::weapon_kit
