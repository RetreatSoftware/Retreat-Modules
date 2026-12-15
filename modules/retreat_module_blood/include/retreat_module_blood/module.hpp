// Blood: a spray of small falling drops wherever something with hit points loses some (port of `lib.rs`).
//
// Render only (not synced, not hashed, hits nothing). It watches the contract's synced Health instead of HitApplied,
// which only the authoritative machine has: so every machine shows it, for players and monsters alike. A blocked hit
// takes nothing and so bleeds nothing; a changed maximum is not a hit; the first sight of an entity is silent.
// Replayed ticks are skipped. The drops are this module's own entities because the engine's VisualEffects cannot move.
//
// Command: `assert.blood_sprays <count>` (sprays shown on this machine so far).
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_blood {

// Sprays shown on this machine so far (a resource).
struct BloodLog {
    std::uint64_t sprays = 0;
};

// One flying drop (a component of the drop's entity).
struct BloodDrop {
    gameplay_api::Vec3 velocity{};
    std::uint32_t ticks_left = 0;
};

// The hit points each body had at the last tick that was not a replay, by entity name (a resource).
struct BloodMemory {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    std::map<std::string, gameplay_api::Health, std::less<>> seen;
};

// Where drop `index` starts (from the body's middle) and how fast it leaves: a fixed pattern around the body, so
// runs are reproducible.
struct DropLaunch {
    gameplay_api::Vec3 offset;
    gameplay_api::Vec3 velocity;
};
[[nodiscard]] DropLaunch drop_launch(std::uint32_t index);

// Adds blood.
void install_blood(engine_api::App& app);

}  // namespace retreat::modules_blood
