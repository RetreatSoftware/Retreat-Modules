// The pure drawing rules of a special's telegraph (port of the pure functions of `special.rs`).
#include "retreat_module_monsters/special_effects.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/trig.hpp"

namespace retreat::modules_monsters {

namespace {

namespace math = coresdk_math;

constexpr float tau = 2.0F * std::numbers::pi_v<float>;
constexpr float radians_per_degree = 0.017453292F;
// Segments per crack and how far each bends from the last (degrees).
constexpr std::uint32_t crack_segments = 3;
constexpr float crack_bend_degrees = 22.0F;
// The share of a crack's full length shown at the start (it grows to 1 at the hit).
constexpr float crack_start_share = 0.3F;
// How far from a spot's middle the boulders land, as a share of its radius.
constexpr float rock_spread = 0.45F;
// A boulder's block proportions, its tilt (radians), and the second, smaller block fused to it.
constexpr Vec3 boulder_shape{1.0F, 0.72F, 0.86F};
constexpr float boulder_tilt = 0.32F;
constexpr float boulder_chip_share = 0.62F;
constexpr Vec3 boulder_chip_offset{0.28F, 0.2F, -0.18F};
constexpr float boulder_chip_turn = 0.8F;
// How far the dust burst grows (shares of the spot's radius: at the hit and at its end).
constexpr float dust_start_share = 0.7F;
constexpr float dust_end_share = 1.6F;
// Debris per spot thrown off at the hit: its size (share of the boulder size), how far out it flies (share of the spot's
// radius) and how high its arc goes (metres).
constexpr std::uint32_t debris_per_spot = 6;
constexpr float debris_size_share = 0.16F;
constexpr float debris_reach_share = 1.5F;
constexpr float debris_arc = 0.7F;
// How far a ring crystal leans out from upright at most (radians); each leans 60 to 120% of it.
constexpr float crystal_lean = 0.42F;
// The middle crystal's small lean (radians).
constexpr float crystal_middle_lean = 0.1F;

// Half the vertical extent of a box of `size` turned by `rotation` (how high its middle must stand for its lowest corner
// to touch the ground).
float block_half_height(Vec3 size, Quat rotation) {
    const Vec3 half{size.x / 2.0F, size.y / 2.0F, size.z / 2.0F};
    const Vec3 axis_x = math::rotate(rotation, Vec3{1.0F, 0.0F, 0.0F});
    const Vec3 axis_y = math::rotate(rotation, Vec3{0.0F, 1.0F, 0.0F});
    const Vec3 axis_z = math::rotate(rotation, Vec3{0.0F, 0.0F, 1.0F});
    return std::fabs(axis_x.y) * half.x + std::fabs(axis_y.y) * half.y + std::fabs(axis_z.y) * half.z;
}

}  // namespace

Quat rotation_y(float radians) {
    return math::quat_from_axis_angle(Vec3{0.0F, 1.0F, 0.0F}, radians);
}

Quat rotation_x(float radians) {
    return math::quat_from_axis_angle(Vec3{1.0F, 0.0F, 0.0F}, radians);
}

Quat rotation_z(float radians) {
    return math::quat_from_axis_angle(Vec3{0.0F, 0.0F, 1.0F}, radians);
}

std::vector<RockPiece> rising_crystals(const MonsterCrystals& crystals, float radius, float since_hit) {
    std::vector<RockPiece> pieces;
    if (since_hit < 0.0F || since_hit >= crystals.after_hit_seconds()) {
        return pieces;
    }
    const float share = math::min_of(since_hit / crystals.rise_seconds, 1.0F);
    const float grown = 1.0F - (1.0F - share) * (1.0F - share);
    for (std::uint32_t index = 0; index < crystals.count; ++index) {
        float out = 0.0F;
        float lean = crystal_middle_lean;
        float size = 1.0F;
        if (index != 0) {
            out = radius * (0.2F + 0.08F * static_cast<float>(index % 2));
            lean = crystal_lean * (0.6F + 0.3F * static_cast<float>(index % 3));
            size = 0.45F + 0.17F * static_cast<float>(index % 3);
        }
        const std::uint32_t before = index > 0 ? index - 1 : 0;
        const std::uint32_t others = std::max<std::uint32_t>(crystals.count > 0 ? crystals.count - 1 : 0, 1);
        const float angle = tau * static_cast<float>(before) / static_cast<float>(others) + 0.4F;
        const float height = crystals.height * size;
        const float width = crystals.width * (0.6F + 0.4F * size);
        const Vec3 outward{math::sine(angle), 0.0F, math::cosine(angle)};
        // Lean outward, then spin the shard about its own axis so no two show the same facet.
        const Quat rotation = rotation_y(angle) * rotation_x(lean) * rotation_y(1.1F * static_cast<float>(index));
        const Vec3 base = outward * out + Vec3{0.0F, 1.0F, 0.0F} * (-height * (1.0F - grown));
        const Vec3 axis = math::rotate(rotation, Vec3{0.0F, 1.0F, 0.0F});
        pieces.push_back(RockPiece{.offset = base + axis * (height / 2.0F),
                                   .rotation = rotation,
                                   .size = Vec3{width, height, width},
                                   .main = true});
    }
    return pieces;
}

std::vector<CrackPiece> mark_cracks(const MonsterMarkTelegraph& telegraph, float radius, float progress) {
    const float reach = math::max_of(radius - telegraph.rim, 0.0F);
    const float grown = crack_start_share + (1.0F - crack_start_share) * math::clamp(progress, 0.0F, 1.0F);
    const float piece = reach * grown / static_cast<float>(crack_segments);
    std::vector<CrackPiece> pieces;
    for (std::uint32_t crack = 0; crack < telegraph.cracks; ++crack) {
        float yaw = tau * static_cast<float>(crack) / static_cast<float>(telegraph.cracks);
        Vec3 from{};
        for (std::uint32_t segment = 0; segment < crack_segments; ++segment) {
            const float side = (crack + segment) % 2 == 0 ? 1.0F : -1.0F;
            if (segment > 0) {
                yaw += side * (crack_bend_degrees * radians_per_degree);
            }
            const Vec3 direction{math::sine(yaw), 0.0F, math::cosine(yaw)};
            const Vec3 to = from + direction * piece;
            const Vec3 sum = from + to;
            pieces.push_back(CrackPiece{.middle = Vec3{sum.x / 2.0F, sum.y / 2.0F, sum.z / 2.0F}, .yaw = yaw, .length = piece});
            from = to;
        }
    }
    return pieces;
}

std::vector<RockPiece> falling_rocks(const MonsterRockfall& rockfall, float radius, float seconds, float hit_seconds) {
    std::vector<RockPiece> pieces;
    if (seconds < rockfall.from_seconds || seconds >= hit_seconds + rockfall.rest_seconds) {
        return pieces;
    }
    const float share =
        math::min_of((seconds - rockfall.from_seconds) / (hit_seconds - rockfall.from_seconds), 1.0F);
    const float drop = rockfall.height * (1.0F - share * share);
    const float golden = std::numbers::pi_v<float> * (3.0F - std::sqrt(5.0F));
    for (std::uint32_t index = 0; index < rockfall.rocks; ++index) {
        const float along = std::sqrt((static_cast<float>(index) + 0.5F) / static_cast<float>(rockfall.rocks));
        const float angle = golden * static_cast<float>(index) + 0.6F;
        const float out = radius * rock_spread * along;
        // Boulders differ a little in size and start a little apart in height.
        const float size = rockfall.size * (0.8F + 0.4F * static_cast<float>((index * 7) % 5) / 4.0F);
        const float stagger = rockfall.height * 0.15F * static_cast<float>((index * 3) % 4) / 3.0F * (1.0F - share);
        const Vec3 block = boulder_shape * size;
        const Quat rotation = rotation_y(angle * 1.7F) *
                              rotation_x(boulder_tilt * (index % 2 == 0 ? 1.0F : -1.0F)) *
                              rotation_z(boulder_tilt * 0.6F);
        // The bottom of the tilted block touches the ground at the hit.
        const float lowest = block_half_height(block, rotation);
        const Vec3 middle{math::sine(angle) * out, drop + stagger + lowest, math::cosine(angle) * out};
        pieces.push_back(RockPiece{.offset = middle, .rotation = rotation, .size = block, .main = true});
        const float chip_size = boulder_chip_share * size;
        const Vec3 chip{chip_size * boulder_shape.z, chip_size * boulder_shape.x, chip_size * boulder_shape.y};
        const Quat chip_rotation = rotation * rotation_y(boulder_chip_turn);
        const Vec3 chip_middle = middle + math::rotate(rotation, boulder_chip_offset * size);
        // Never below the ground once landed.
        const float chip_floor = block_half_height(chip, chip_rotation);
        pieces.push_back(RockPiece{.offset = Vec3{chip_middle.x, math::max_of(chip_middle.y, chip_floor + drop), chip_middle.z},
                                   .rotation = chip_rotation,
                                   .size = chip,
                                   .main = false});
    }
    return pieces;
}

std::optional<DustPuff> impact_dust(const MonsterRockfall& rockfall, float radius, float seconds, float hit_seconds) {
    const float since = seconds - hit_seconds;
    if (since < 0.0F || since >= rockfall.dust_seconds) {
        return std::nullopt;
    }
    const float share = since / rockfall.dust_seconds;
    const float grow = 1.0F - (1.0F - share) * (1.0F - share);
    return DustPuff{.radius = radius * (dust_start_share + (dust_end_share - dust_start_share) * grow),
                    .opacity = rockfall.dust_opacity * (1.0F - share)};
}

std::vector<RockPiece> impact_debris(const MonsterRockfall& rockfall, float radius, float seconds, float hit_seconds) {
    std::vector<RockPiece> pieces;
    const float since = seconds - hit_seconds;
    if (since < 0.0F || since >= rockfall.dust_seconds) {
        return pieces;
    }
    const float share = since / rockfall.dust_seconds;
    const float size = rockfall.size * debris_size_share;
    for (std::uint32_t index = 0; index < debris_per_spot; ++index) {
        const float angle = tau * static_cast<float>(index) / static_cast<float>(debris_per_spot) + 0.3F;
        const float out = radius * (0.3F + (debris_reach_share - 0.3F) * share);
        const float up = debris_arc * 4.0F * share * (1.0F - share);
        pieces.push_back(RockPiece{.offset = Vec3{math::sine(angle) * out, up + size / 2.0F, math::cosine(angle) * out},
                                   .rotation = rotation_y(angle) * rotation_x(share * 6.0F),
                                   .size = Vec3{size, size, size},
                                   .main = false});
    }
    return pieces;
}

}  // namespace retreat::modules_monsters
