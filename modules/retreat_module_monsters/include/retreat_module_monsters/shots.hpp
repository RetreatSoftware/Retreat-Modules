// A ranged monster's projectile (Rust `shots.rs`): where it leaves and what it is called.
#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "retreat_module_monsters/attacks.hpp"

namespace retreat::modules_monsters {

// Where a projectile leaves and where it goes, from the monster's feet and the yaw it aims along (held through the
// wind-up). Pure. First the muzzle, then the unit launch direction.
[[nodiscard]] std::pair<Vec3, Vec3> muzzle(const MonsterProjectile& shot, const Vec3& feet, float yaw);

// The name of the projectile a monster's `shots`-th attack throws (the same on every machine).
[[nodiscard]] std::string projectile_name(const std::string& monster, std::uint32_t shots);

}  // namespace retreat::modules_monsters
