// A swing that hurts what it touches (port of `strike.rs`; free aim): the engine's lag-compensated arc cast, then one
// HitRequested per living combatant it touched that the attacker may hurt.
#pragma once

#include <cstdint>
#include <vector>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::combat_kit {

// One swing.
struct Swing {
    engine_api::Entity attacker{};
    // Where the arc starts (the attacker's chest).
    gameplay_api::Vec3 origin{};
    // The middle of the arc.
    gameplay_api::Vec3 forward{};
    float arc_degrees = 0.0F;
    float reach = 0.0F;
    // Radius of each swept ball.
    float radius = 0.0F;
    // Balls across the arc (more for wider arcs).
    std::uint32_t rays = 1;
    std::uint32_t damage = 0;
    gameplay_api::HitKind kind = gameplay_api::HitKind::Melee;
};

// Casts `swing` as the world was at server tick `view_tick` and writes a hit for each target it touched; returns the
// targets hit, sorted by name. Call it only where hits are decided.
std::vector<engine_api::Entity> swing_hits(engine_api::World& world, const Swing& swing, double view_tick);

}  // namespace retreat::combat_kit
