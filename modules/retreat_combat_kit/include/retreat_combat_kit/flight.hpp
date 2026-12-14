// One tick of the contract's projectiles (port of `flight.rs`). Runs on every machine (the shooter's client predicts
// its own); hits are written only where the game is decided.
#pragma once

#include <cstdint>

#include "retreat_engine_api/ui_color.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/projectile.hpp"

namespace retreat::combat_kit {

// An ended projectile stays this many ticks, so every client hears of its end.
inline constexpr std::uint32_t projectile_linger_ticks = 16;

// Moves every projectile of `source` in name order; one that meets a body stops there, hurts it if the shooter may
// (authoritative machine only), and is removed after projectile_linger_ticks. `hit_color` is the flash where it ends.
void fly_projectiles(engine_api::World& world, gameplay_api::ProjectileSource source, engine_api::SrgbColor hit_color);

}  // namespace retreat::combat_kit
