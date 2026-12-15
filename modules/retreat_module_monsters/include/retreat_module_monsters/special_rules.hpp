// The pure rules of a special that the simulation depends on: marks, spots, hit shapes and the cooldown (port of the
// pure functions of `special.rs`). The drawing rules are in special_effects.hpp.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_module_monsters/config.hpp"

namespace retreat::modules_monsters {

// Seconds from the `count`-th special of the monster `name` to the next: between the special's two cooldown numbers,
// from a hash of the name and count (alike on every run).
[[nodiscard]] float special_cooldown_seconds(const MonsterSpecial& special, const std::string& name,
                                             std::uint32_t count);

// Which players a special marks (their middles), the target first: without `spots` only the target; with them also the
// nearest other `players` within `max_range` of `monster` on the ground plane, up to `max_marked` in all.
[[nodiscard]] std::vector<Vec3> marked_players(const std::optional<MonsterSpecialSpots>& spots, float max_range,
                                               Vec3 monster, Vec3 target, const std::vector<Vec3>& players);

// Every spot a special hits: each mark, followed with `spots` by its `extra_per_mark` extras on the line from `monster`
// (its feet) through the mark: beyond it, before it, two beyond, two before, and so on, `spacing` apart, at the mark's
// height. A mark on the monster's own spot runs its line along +Z.
[[nodiscard]] std::vector<Vec3> special_spots(const std::optional<MonsterSpecialSpots>& spots, Vec3 monster,
                                              const std::vector<Vec3>& marks);

// The marks a special locks at its start where the monster's feet are `feet`: with aim Feet the target's feet and the
// nearest other players'; Ahead one spot `distance` ahead of `feet` towards the target (along +Z if it stands on the
// monster's spot); Itself its own feet.
[[nodiscard]] std::vector<Vec3> special_marks(const MonsterSpecial& special, Vec3 feet, Vec3 target_feet,
                                              const std::vector<Vec3>& players_feet);

// Every spot of a special in the order they are hit: special_spots, nearest the monster's `feet` first when the special
// staggers its spots (a stable order otherwise kept).
[[nodiscard]] std::vector<Vec3> spots_in_order(const MonsterSpecial& special, Vec3 feet,
                                               const std::vector<Vec3>& marks);

// Seconds from a special's start to the hit of its `index`-th spot (in spots_in_order).
[[nodiscard]] float spot_hit_seconds(const MonsterSpecial& special, std::size_t index);

// Whether `point` lies inside the box of a special's Box area on the ground plane: centred on `spot`, `length` along
// the line from `feet` through `spot`, `width` across.
[[nodiscard]] bool in_special_box(Vec3 feet, Vec3 spot, float length, float width, Vec3 point);

// The yaw (about the up axis, 0 along +Z) of a special box's length: from `feet` towards `spot`.
[[nodiscard]] float special_box_yaw(Vec3 feet, Vec3 spot);

// Where a shockwave's front is `since_hit` seconds after its hit: speed * since_hit metres from its spot; empty before
// the hit and once it has passed `radius`.
[[nodiscard]] std::optional<float> shockwave_front(const MonsterShockwave& wave, float radius, float since_hit);

// Whether a shockwave whose front is `front` metres from its spot `centre` (its ground) hurts a body whose feet are at
// `feet` now: the feet lie in the band from front - width to front on the ground plane and are at most `clear_height`
// above the spot's ground. Walls are the caller's.
[[nodiscard]] bool shockwave_reaches(const MonsterShockwave& wave, Vec3 centre, float front, Vec3 feet);

// How far a player standing at `from` must walk (on the ground plane) to stand outside every spot of `radius`: the
// shortest of 32 directions, searched in 5 cm steps up to 20 m. The measure of "never more than can be dodged".
[[nodiscard]] float escape_distance(const std::vector<Vec3>& spots, float radius, Vec3 from);

// Seconds from a special's start until nothing of it is drawn any more with `spots` spots: the last spot's hit plus
// what follows a hit (boulders and dust, crystals, a box's flash, the shockwave's travel).
[[nodiscard]] float special_drawn_until(const MonsterSpecial& special, std::size_t spots);

// Seconds a box area's flash fades over after the hit.
inline constexpr float box_flash_seconds = 0.35F;

}  // namespace retreat::modules_monsters
