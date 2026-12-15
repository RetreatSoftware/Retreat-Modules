// An area kind's burst and the shared area hit (Rust `burst.rs`, sim part): who a burst or a special hurts.
//
// - in_burst: a body whose middle is within `radius` of the feet on the ground plane (pure).
// - fragment_flights: where each fragment of the burst's ring leaves and how it flies (pure).
// - area_hits_where: one HitRequested per combatant the monster may harm that `reach` puts inside the area and no wall
//   hides from the first point it may be hit from. Combatants are visited in name order. Where the game is decided.
#pragma once

#include <functional>
#include <utility>
#include <vector>

#include "retreat_engine_api/world.hpp"
#include "retreat_module_monsters/attacks.hpp"

namespace retreat::modules_monsters {

[[nodiscard]] bool in_burst(const Vec3& feet, float radius, const Vec3& middle);

struct FragmentFlight {
    Vec3 from;
    Vec3 velocity;
};

[[nodiscard]] std::vector<FragmentFlight> fragment_flights(const MonsterFragments& fragments, const Vec3& feet,
                                                           float yaw);

// Points a hit on a combatant at `middle` may come from (empty: outside every part of the area).
using HitSources = std::function<std::vector<Vec3>(const Vec3& middle)>;

std::vector<engine_api::Entity> area_hits_where(engine_api::World& world, engine_api::Entity attacker, std::uint32_t damage,
                                                const std::vector<engine_api::Entity>& already,
                                                const HitSources& reach);

// One burst of `radius` around `feet`, hit from `middle`.
std::vector<engine_api::Entity> burst_hits(engine_api::World& world, engine_api::Entity attacker, const Vec3& middle,
                                           const Vec3& feet, float radius, std::uint32_t damage);

// Several circles at once: a combatant inside several is hit once, from the first circle that reaches it.
std::vector<engine_api::Entity> area_hits(engine_api::World& world, engine_api::Entity attacker,
                                          const std::vector<std::pair<Vec3, Vec3>>& circles_middle_feet, float radius,
                                          std::uint32_t damage);

}  // namespace retreat::modules_monsters
