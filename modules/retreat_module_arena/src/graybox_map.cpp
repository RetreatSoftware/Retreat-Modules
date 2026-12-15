// The graybox arena. The box coordinates are the layout of the user's NetworkStudy arena, kept in its units
// (centimetres, Z up) so they can be compared with it, and converted by source_cm_to_retreat. The spawn points are
// Retreat's own, in metres.
#include <array>
#include <string>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_module_arena/module.hpp"

namespace retreat::modules_arena {

namespace {

using gameplay_api::Vec3;

constexpr float centimetres_per_metre = 100.0F;

struct SourceBox {
    const char* name = "";
    PieceKind kind = PieceKind::Floor;
    std::array<float, 3> from{};  // two opposite corners in source centimetres, Z up
    std::array<float, 3> to{};
};

// The floor is thick so nothing tunnels through it; its top is height 0. Walls are named by the side as seen from the
// arena center looking along -Z.
constexpr std::array<SourceBox, 17> boxes{{
    {.name = "floor", .kind = PieceKind::Floor, .from = {-3000.0F, -3000.0F, -200.0F}, .to = {3000.0F, 3000.0F, 0.0F}},
    {.name = "wall_south",
     .kind = PieceKind::Wall,
     .from = {-3100.0F, -3100.0F, 0.0F},
     .to = {-3000.0F, 3100.0F, 400.0F}},
    {.name = "wall_north",
     .kind = PieceKind::Wall,
     .from = {3000.0F, -3100.0F, 0.0F},
     .to = {3100.0F, 3100.0F, 400.0F}},
    {.name = "wall_west",
     .kind = PieceKind::Wall,
     .from = {-3000.0F, -3100.0F, 0.0F},
     .to = {3000.0F, -3000.0F, 400.0F}},
    {.name = "wall_east", .kind = PieceKind::Wall, .from = {-3000.0F, 3000.0F, 0.0F}, .to = {3000.0F, 3100.0F, 400.0F}},
    {.name = "platform_low",
     .kind = PieceKind::Platform,
     .from = {800.0F, -500.0F, 0.0F},
     .to = {1600.0F, 500.0F, 100.0F}},
    {.name = "platform_high",
     .kind = PieceKind::Platform,
     .from = {1600.0F, -500.0F, 0.0F},
     .to = {2300.0F, 500.0F, 200.0F}},
    {.name = "cover_1", .kind = PieceKind::Cover, .from = {-900.0F, -300.0F, 0.0F}, .to = {-700.0F, -100.0F, 100.0F}},
    {.name = "cover_2", .kind = PieceKind::Cover, .from = {-900.0F, 300.0F, 0.0F}, .to = {-700.0F, 500.0F, 200.0F}},
    {.name = "cover_3", .kind = PieceKind::Cover, .from = {-1600.0F, 0.0F, 0.0F}, .to = {-1200.0F, 200.0F, 120.0F}},
    {.name = "cover_4", .kind = PieceKind::Cover, .from = {-400.0F, 1200.0F, 0.0F}, .to = {0.0F, 1400.0F, 100.0F}},
    {.name = "cover_5", .kind = PieceKind::Cover, .from = {300.0F, -1500.0F, 0.0F}, .to = {700.0F, -1300.0F, 100.0F}},
    {.name = "cover_6",
     .kind = PieceKind::Cover,
     .from = {-2200.0F, -1800.0F, 0.0F},
     .to = {-1800.0F, -1400.0F, 200.0F}},
    {.name = "cover_7", .kind = PieceKind::Cover, .from = {1200.0F, 1500.0F, 0.0F}, .to = {1400.0F, 1700.0F, 150.0F}},
    {.name = "pillar_1", .kind = PieceKind::Pillar, .from = {-300.0F, -900.0F, 0.0F}, .to = {-200.0F, -800.0F, 400.0F}},
    {.name = "pillar_2", .kind = PieceKind::Pillar, .from = {300.0F, 900.0F, 0.0F}, .to = {400.0F, 1000.0F, 400.0F}},
    {.name = "pillar_3",
     .kind = PieceKind::Pillar,
     .from = {-1500.0F, 1500.0F, 0.0F},
     .to = {-1400.0F, 1600.0F, 400.0F}},
}};

// The staircase up to the low platform: each step starts further along and is higher, and all end where the platform
// begins. 10 cm risers, so a character needs a step height of at least 0.1 m.
constexpr int stair_steps = 10;
constexpr float stair_start_x = 200.0F;
constexpr float stair_end_x = 800.0F;
constexpr float stair_half_width = 150.0F;
constexpr float stair_rise = 10.0F;

// Spawn points on the floor near the walls, (x, z) in metres, all facing the center.
constexpr std::array<std::array<float, 2>, 8> spawn_xz{{{0.0F, 26.0F},
                                                        {0.0F, -26.0F},
                                                        {26.0F, 0.0F},
                                                        {-26.0F, 0.0F},
                                                        {24.0F, 24.0F},
                                                        {-24.0F, -24.0F},
                                                        {24.0F, -24.0F},
                                                        {-24.0F, 24.0F}}};

struct Spot {
    const char* name = "";
    const char* kind = "";
    std::array<float, 3> feet{};
};

// Health and ammunition around the floor, rockets east and west, the launcher on the high platform.
constexpr std::array<Spot, 11> pickup_spots{{
    {.name = "health_west", .kind = "health", .feet = {-20.0F, 0.0F, -6.0F}},
    {.name = "health_east", .kind = "health", .feet = {20.0F, 0.0F, 6.0F}},
    {.name = "health_north", .kind = "health", .feet = {10.0F, 0.0F, -10.0F}},
    {.name = "health_south", .kind = "health", .feet = {-12.0F, 0.0F, 12.0F}},
    {.name = "ammo_southeast", .kind = "ammo", .feet = {14.0F, 0.0F, 18.0F}},
    {.name = "ammo_northwest", .kind = "ammo", .feet = {-14.0F, 0.0F, -14.0F}},
    {.name = "ammo_northeast", .kind = "ammo", .feet = {20.0F, 0.0F, -20.0F}},
    {.name = "ammo_southwest", .kind = "ammo", .feet = {-22.0F, 0.0F, 18.0F}},
    {.name = "rockets_east", .kind = "rockets", .feet = {22.0F, 0.0F, -4.0F}},
    {.name = "rockets_west", .kind = "rockets", .feet = {-22.0F, 0.0F, 4.0F}},
    {.name = "launcher_platform", .kind = "launcher", .feet = {-3.5F, 2.0F, -21.5F}},
}};

// A piece from two opposite corners in source units (the conversion flips an axis, so the corners are re-sorted).
MapPiece piece(std::string name, PieceKind kind, Vec3 from, Vec3 to) {
    const Vec3 a = source_cm_to_retreat(from);
    const Vec3 b = source_cm_to_retreat(to);
    const auto low = [](float left, float right) { return left < right ? left : right; };
    const auto high = [](float left, float right) { return left < right ? right : left; };
    return {.name = std::move(name),
            .kind = kind,
            .min = Vec3(low(a.x, b.x), low(a.y, b.y), low(a.z, b.z)),
            .max = Vec3(high(a.x, b.x), high(a.y, b.y), high(a.z, b.z))};
}

}  // namespace

Vec3 source_cm_to_retreat(Vec3 source) {
    return {source.y / centimetres_per_metre, source.z / centimetres_per_metre, -source.x / centimetres_per_metre};
}

Vec3 retreat_to_source_cm(Vec3 position) {
    return {-position.z * centimetres_per_metre, position.x * centimetres_per_metre,
            position.y * centimetres_per_metre};
}

ArenaMap graybox_map() {
    ArenaMap map;
    map.half_extent = 30.0F;
    for (const SourceBox& box : boxes) {
        map.pieces.push_back(piece(box.name, box.kind, Vec3(box.from[0], box.from[1], box.from[2]),
                                   Vec3(box.to[0], box.to[1], box.to[2])));
    }
    const float tread = (stair_end_x - stair_start_x) / static_cast<float>(stair_steps);
    for (int step = 0; step < stair_steps; ++step) {
        const float x = stair_start_x + (static_cast<float>(step) * tread);
        const float height = static_cast<float>(step + 1) * stair_rise;
        map.pieces.push_back(piece("stair_" + std::to_string(step + 1), PieceKind::Stair,
                                   Vec3(x, -stair_half_width, 0.0F), Vec3(stair_end_x, stair_half_width, height)));
    }
    for (const auto& [x, z] : spawn_xz) {
        // Yaw 0 looks along -Z, so this looks from (x, z) at the center.
        map.spawn_points.push_back({.feet = Vec3(x, 0.0F, z), .yaw = coresdk_math::arctangent2(x, z)});
    }
    for (const Spot& spot : pickup_spots) {
        map.pickup_spots.push_back(
            {.name = spot.name, .kind = spot.kind, .feet = Vec3(spot.feet[0], spot.feet[1], spot.feet[2])});
    }
    return map;
}

}  // namespace retreat::modules_arena
