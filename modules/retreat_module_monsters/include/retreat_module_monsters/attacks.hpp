// A kind's basic attack and the shapes it may take: swing, ranged shot, committed strike, sweep, area burst (game data;
// port of the attack types of `lib.rs`). Every `problems` lists what is wrong (empty when valid), naming the owner.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "retreat_coresdk_math/vec3.hpp"

namespace retreat::modules_monsters {

using Vec3 = coresdk_math::Vec3;
using Color3 = std::array<float, 3>;

// A monster's attack.
struct MonsterAttack {
    std::uint32_t damage = 0;
    float reach = 0.0F;
    float arc_degrees = 0.0F;
    // The telegraph before the swing lands.
    float windup_seconds = 0.0F;
    // Standing still after a swing.
    float recover_seconds = 0.0F;
    // It does not turn through the wind-up or at the hit: the direction it faced when the wind-up began is where the
    // swing goes. Ranged, strike, sweep and area kinds always commit.
    bool commit_aim = false;

    [[nodiscard]] bool operator==(const MonsterAttack&) const = default;
};

// What leaves a ranged monster's socket at its attack's hit time (the cave spider's venom glob). One source: every
// number is measured from the rig and the attack clip.
struct MonsterProjectile {
    // Where it leaves, in the monster's own frame at the release frame: metres in front of its body's middle, to its
    // left, and above its feet.
    float muzzle_forward = 0.0F;
    float muzzle_side = 0.0F;
    float muzzle_height = 0.0F;
    // Degrees the launch direction points above the horizontal, and off the monster's front to its left.
    float launch_pitch_degrees = 0.0F;
    float launch_yaw_degrees = 0.0F;
    // Metres per second.
    float speed = 0.0F;
    float radius = 0.0F;
    // Metres it flies before it falls short (at least the attack's reach).
    float flight = 0.0F;
    // Colour (sRGB) and glow of the glob and of the splash where it ends.
    Color3 color{};
    float glow = 0.0F;

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner, float reach) const;
    [[nodiscard]] bool operator==(const MonsterProjectile&) const = default;
};

// A ranged kind's own rules: it keeps its distance and throws a MonsterProjectile along the aim it took when the wind-up
// began instead of swinging.
struct MonsterRanged {
    // A player nearer than this makes it back away without turning.
    float keep_distance = 0.0F;
    // Metres per second while backing away.
    float back_speed = 0.0F;
    MonsterProjectile projectile{};

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner, float reach) const;
    [[nodiscard]] bool operator==(const MonsterRanged&) const = default;
};

// A melee kind's committed strike on a spot in front of it (the Hollow Miner's Pickaxe Swing): one ball of `radius` is
// swept from its body to the spot `forward` metres ahead and `side` to its left.
struct MonsterStrike {
    float forward = 0.0F;
    // Negative: to its right.
    float side = 0.0F;
    float radius = 0.0F;

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner) const;
    // The horizontal direction from the body to the struck spot and its distance, for a body facing `forward` (unit,
    // horizontal) with `left` its left.
    [[nodiscard]] std::pair<Vec3, float> aim(Vec3 forward_axis, Vec3 left) const;
    [[nodiscard]] bool operator==(const MonsterStrike&) const = default;
};

// Radius (metres) of the balls a MonsterSweep sweeps: their outer edge reaches the tip.
inline constexpr float sweep_ball_radius = 0.3F;

// A melee kind's committed sweep across a frontal arc (the Lost Foreman's Pickaxe Cleave): from `from_degrees` to
// `to_degrees` (bearings off its front, to its left positive), out to `reach` metres from the body's middle.
struct MonsterSweep {
    float from_degrees = 0.0F;
    float to_degrees = 0.0F;
    float reach = 0.0F;

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner) const;
    // The arc's middle as a horizontal direction for a body facing `forward` with `left` its left, and the arc's width.
    [[nodiscard]] std::pair<Vec3, float> aim(Vec3 forward_axis, Vec3 left) const;
    [[nodiscard]] bool operator==(const MonsterSweep&) const = default;
};

// The ground circle every client sees while an area attack winds up (render only).
struct MonsterTelegraph {
    Color3 color{};
    // Opacity of the full disc (the rim is drawn more solid, the growing disc in between).
    float opacity = 0.0F;
    // Metres: the rim's width inside the radius.
    float rim = 0.0F;

    [[nodiscard]] bool operator==(const MonsterTelegraph&) const = default;
};

// What flies out of an area attack at its hit (render only, derived on every machine from the shared swing count): a
// ring of `count` small glowing balls leaves the attack clip's release point and flies outward.
struct MonsterFragments {
    float from_forward = 0.0F;
    float from_side = 0.0F;
    float from_height = 0.0F;
    std::uint32_t count = 0;
    // Metres per second, outward, and degrees above the horizontal.
    float speed = 0.0F;
    float pitch_degrees = 0.0F;
    float radius = 0.0F;
    // Metres each flies before it goes.
    float flight = 0.0F;
    Color3 color{};
    float glow = 0.0F;

    [[nodiscard]] bool operator==(const MonsterFragments&) const = default;
};

// An area attack around the monster (the Crystal Crawler's Crystal Burst): at the wind-up's end every combatant within
// `radius` of the monster's feet takes the attack's damage unless a wall stands between.
struct MonsterArea {
    float radius = 0.0F;
    float cooldown_seconds = 0.0F;
    MonsterTelegraph telegraph{};
    MonsterFragments fragments{};

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner, float reach) const;
    [[nodiscard]] bool operator==(const MonsterArea&) const = default;
};

}  // namespace retreat::modules_monsters
