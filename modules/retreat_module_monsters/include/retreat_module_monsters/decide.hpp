// What a monster decides each tick: the pure rule `decide` (port of the pure part of `brain.rs`). The systems that move
// and swing are in src/think.cpp.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/mode.hpp"

namespace retreat::modules_monsters {

// What the brain knows of a kind's special this tick.
struct SpecialSenses {
    // It starts with its target this far away or more (on the ground plane) ...
    float min_range = 0.0F;
    // ... and this far or less.
    float max_range = 0.0F;
    // Ticks from the start to the hit.
    std::uint32_t hit_ticks = 0;
    std::uint32_t recover_ticks = 0;
    // Its cooldown is over.
    bool ready = false;

    [[nodiscard]] bool operator==(const SpecialSenses&) const = default;
};

// What a monster knows this tick (horizontal positions matter; heights are ignored).
struct Senses {
    Mode mode = Mode::Idle;
    // Ticks left of a wind-up or recovery.
    std::uint32_t timer = 0;
    Vec3 position{};
    Vec3 home{};
    // The player it should go for (nearest noticed, in its area), if any.
    std::optional<Vec3> target{};
    float reach = 0.0F;
    float leash = 0.0F;
    std::uint32_t windup_ticks = 0;
    std::uint32_t recover_ticks = 0;
    // Ticks it stands noticing a player before a chase (0: it chases at once).
    std::uint32_t notice_ticks = 0;
    // A ranged kind's keep_distance (empty: it fights in melee). A target nearer than this makes it back away.
    std::optional<float> keep_distance{};
    // It does not turn through its wind-up or at the hit: what the player saw it aim at is where the attack goes.
    bool commit_aim = false;
    // An area kind's burst is still cooling down: with a target in reach it stands facing it instead of winding up.
    bool cooling = false;
    // A kind's special (empty: it has one attack).
    std::optional<SpecialSenses> special{};

    [[nodiscard]] bool operator==(const Senses&) const = default;
};

// What it does.
struct Decision {
    Mode mode = Mode::Idle;
    std::uint32_t timer = 0;
    // Where to walk (empty: stand).
    std::optional<Vec3> walk_to{};
    // Where to look.
    std::optional<Vec3> face{};
    // The swing lands this tick.
    bool swing = false;
    // The special lands this tick.
    bool special_hit = false;
    // Back home: full health again.
    bool heal = false;

    [[nodiscard]] bool operator==(const Decision&) const = default;
};

// The behaviour rule (pure; see the module docs).
[[nodiscard]] Decision decide(const Senses& senses);

// Which of `specials` starts now against a target `distance` metres away (on the ground plane): none while `gap` ticks
// are left since the last special; otherwise the first whose cooldown is over (`cooldowns`, missing entries ready) and
// whose band holds the distance.
[[nodiscard]] std::optional<std::size_t> pick_special(const std::vector<MonsterSpecial>& specials,
                                                      const std::vector<std::uint32_t>& cooldowns, std::uint32_t gap,
                                                      float distance);

// Where a melee hit is swept: its direction, arc, length, ball radius and ball count.
struct SwingShape {
    Vec3 forward{};
    float arc_degrees = 0.0F;
    float reach = 0.0F;
    float radius = 0.0F;
    std::uint32_t rays = 0;

    [[nodiscard]] bool operator==(const SwingShape&) const = default;
};

// The melee hit of `kind` facing `forward` (`left` its left): a committed strike sweeps one ball of its radius from the
// body to its spot; a sweep crosses its own arc with balls whose outer edge reaches its tip; otherwise the arc swing of
// the attack's arc, 0.3 m balls out to its reach plus 0.3 m.
[[nodiscard]] SwingShape swing_shape(const MonsterKind& kind, Vec3 forward, Vec3 left);

}  // namespace retreat::modules_monsters
