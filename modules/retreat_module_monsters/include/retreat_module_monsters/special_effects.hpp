// The pure drawing rules of a special's telegraph: cracks, falling rocks, dust, debris and rising crystals (port of the
// pure functions of `special.rs`). Render only: nothing here changes the simulation.
#pragma once

#include <vector>

#include "retreat_coresdk_math/quat.hpp"
#include "retreat_module_monsters/config.hpp"

namespace retreat::modules_monsters {

using Quat = coresdk_math::Quat;

// One straight piece of a crack: its middle (relative to the mark, on the ground plane), its direction as a yaw about
// the up axis (0 runs along +Z) and its length.
struct CrackPiece {
    Vec3 middle{};
    float yaw = 0.0F;
    float length = 0.0F;
};

// One block of a boulder or one piece of debris: where its middle is (relative to the spot's ground), how it is turned,
// its box size and whether it is a boulder's main block (counted by `assert.monster_rocks`) or a fused block or debris.
struct RockPiece {
    Vec3 offset{};
    Quat rotation{};
    Vec3 size{};
    bool main = false;
};

// The impact dust of one spot: a disc on the ground of `radius` at `opacity`.
struct DustPuff {
    float radius = 0.0F;
    float opacity = 0.0F;
};

// The rotation of `radians` about the up axis, and about the X and Z axes.
[[nodiscard]] Quat rotation_y(float radians);
[[nodiscard]] Quat rotation_x(float radians);
[[nodiscard]] Quat rotation_z(float radians);

// The crystals of one spot `since_hit` seconds after that spot's hit: none before it or after rise + rest seconds; a
// cluster of `count` pointed shards: the first the tallest, nearly upright in the middle, the others shorter in a tight
// ring around it, each leaning outward and turned its own way. They rise from below the ground with a fast start to
// full height at `rise_seconds`, then stand.
[[nodiscard]] std::vector<RockPiece> rising_crystals(const MonsterCrystals& crystals, float radius, float since_hit);

// The cracks of a mark of `radius` at `progress` (0 at the special's start, 1 at its hit): each of the telegraph's
// `cracks` runs out from the middle in 3 pieces bending left and right, evenly spread round the circle, and reaches the
// rim's inside at the hit.
[[nodiscard]] std::vector<CrackPiece> mark_cracks(const MonsterMarkTelegraph& telegraph, float radius, float progress);

// The boulders of one spot of `radius`, `seconds` after the special's start: none before the rockfall's from_seconds;
// until the hit `rocks` boulders spread inside the circle, each falling from `height` with a quickening fall, its
// bottom touching the ground at the hit; then lying on the ground for rest_seconds; then none.
[[nodiscard]] std::vector<RockPiece> falling_rocks(const MonsterRockfall& rockfall, float radius, float seconds,
                                                   float hit_seconds);

// The dust burst of one spot of `radius`, `seconds` after the special's start: from the hit for dust_seconds, a disc
// growing (fast first) while its opacity fades to nothing; empty outside.
[[nodiscard]] std::optional<DustPuff> impact_dust(const MonsterRockfall& rockfall, float radius, float seconds,
                                                  float hit_seconds);

// The debris of one spot: from the hit for dust_seconds, 6 small chunks thrown out from the middle in even directions
// along an arc, back on the ground at the end; none outside.
[[nodiscard]] std::vector<RockPiece> impact_debris(const MonsterRockfall& rockfall, float radius, float seconds,
                                                   float hit_seconds);

}  // namespace retreat::modules_monsters
