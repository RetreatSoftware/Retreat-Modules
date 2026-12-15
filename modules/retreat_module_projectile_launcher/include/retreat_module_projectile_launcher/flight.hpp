// The pure rules of an explosion (port of flight.rs): how it looks and how much it hurts.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_projectile_launcher/config.hpp"

namespace retreat::modules_projectile_launcher {

// One glowing sphere of an explosion.
struct BlastPart {
    // The end of the effect's id.
    std::string name;
    // From the center of the explosion.
    gameplay_api::Vec3 offset;
    float radius = 0.0F;
    gameplay_api::Vec3 color;
    std::uint32_t ticks = 0;
};

// What an explosion of `radius` looks like: a short bright core, a ball of fire and puffs around it that stay a little
// longer. The puffs end inside the blast radius.
[[nodiscard]] std::vector<BlastPart> blast_look(float radius);

// How far `point` is from the capsule of a character whose middle is at `center`; 0 inside it.
[[nodiscard]] float distance_to_body(gameplay_api::Vec3 point, gameplay_api::Vec3 center,
                                     const gameplay_api::CharacterSize& size);

// Damage at `distance` from the body: `damage` at 0, falling in a straight line to `edge_damage` at the blast radius,
// nothing beyond it.
[[nodiscard]] std::uint32_t blast_damage(const LauncherConfig& config, float distance);

}  // namespace retreat::modules_projectile_launcher
