// Replaces the Rust tests of crates/retreat_module_arena/tests/arena (layout.rs, areas.rs).
#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <string>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_arena/module.hpp"
#include "two_area_map.hpp"

namespace retreat::modules_arena {
namespace {

using gameplay_api::SpawnPoint;
using gameplay_api::Vec3;

bool has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

MapPiece piece(const ArenaMap& map, const std::string& name) {
    for (const MapPiece& found : map.pieces) {
        if (found.name == name) {
            return found;
        }
    }
    ADD_FAILURE() << "no piece `" << name << "`";
    return {};
}

SpawnPoint at(float x, float y, float z) {
    return {.feet = Vec3(x, y, z), .yaw = 0.0F};
}

std::string joined(const ArenaMap& map) {
    std::string text;
    for (const std::string& problem : validate_map(map)) {
        text += problem + "\n";
    }
    return text;
}

TEST(ArenaLayout, SourceAxesMapToRetreatAxesAndBack) {
    EXPECT_EQ(source_cm_to_retreat(Vec3(100.0F, 0.0F, 0.0F)), Vec3(0.0F, 0.0F, -1.0F));
    EXPECT_EQ(source_cm_to_retreat(Vec3(0.0F, 100.0F, 0.0F)), Vec3(1.0F, 0.0F, 0.0F));
    EXPECT_EQ(source_cm_to_retreat(Vec3(0.0F, 0.0F, 100.0F)), Vec3(0.0F, 1.0F, 0.0F));
    for (const Vec3 source : {Vec3(800.0F, -500.0F, 100.0F), Vec3(-3100.0F, 3000.0F, -200.0F)}) {
        const Vec3 back = retreat_to_source_cm(source_cm_to_retreat(source));
        EXPECT_NEAR(back.x, source.x, 1.0e-2F);
        EXPECT_NEAR(back.y, source.y, 1.0e-2F);
        EXPECT_NEAR(back.z, source.z, 1.0e-2F);
    }
}

TEST(ArenaLayout, TheGrayboxIsValidAndKeepsThePlannedDimensions) {
    const ArenaMap map = graybox_map();
    EXPECT_EQ(joined(map), "");
    EXPECT_EQ(map.half_extent, 30.0F);
    EXPECT_EQ(piece(map, "floor").size(), Vec3(60.0F, 2.0F, 60.0F));
    EXPECT_EQ(piece(map, "floor").max.y, 0.0F);
    EXPECT_EQ(piece(map, "platform_low").max.y, 1.0F);
    EXPECT_EQ(piece(map, "platform_high").max.y, 2.0F);
    // Source x 800..1600, y -500..500 (forward and right) becomes z -16..-8, x -5..5.
    EXPECT_EQ(piece(map, "platform_low").min, Vec3(-5.0F, 0.0F, -16.0F));
    EXPECT_EQ(piece(map, "platform_low").max, Vec3(5.0F, 1.0F, -8.0F));
}

TEST(ArenaLayout, OppositeWallsMirrorEachOther) {
    const ArenaMap map = graybox_map();
    const MapPiece west = piece(map, "wall_west");
    const MapPiece east = piece(map, "wall_east");
    EXPECT_EQ(Vec3(-west.center().x, west.center().y, west.center().z), east.center());
    EXPECT_EQ(west.size(), east.size());
    const MapPiece north = piece(map, "wall_north");
    const MapPiece south = piece(map, "wall_south");
    EXPECT_EQ(Vec3(north.center().x, north.center().y, -north.center().z), south.center());
    EXPECT_EQ(north.size(), south.size());
    EXPECT_EQ(west.max.y, 4.0F);
    EXPECT_EQ(north.max.y, 4.0F);
    EXPECT_LT(west.center().x, 0.0F);
    EXPECT_LT(north.center().z, 0.0F);
}

TEST(ArenaLayout, TheStairsClimbInTenCentimetreStepsToTheLowPlatform) {
    const ArenaMap map = graybox_map();
    for (int step = 1; step <= 10; ++step) {
        const MapPiece stair = piece(map, "stair_" + std::to_string(step));
        EXPECT_NEAR(stair.max.y, static_cast<float>(step) * 0.1F, 1.0e-6F);
        EXPECT_NEAR(stair.min.z, -8.0F, 1.0e-6F) << "ends at the platform";
    }
    EXPECT_EQ(piece(map, "stair_10").max.y, piece(map, "platform_low").max.y);
}

TEST(ArenaLayout, ThereIsAClearSpawnPointForEveryPlayerFacingTheCenter) {
    const ArenaMap map = graybox_map();
    EXPECT_GE(map.spawn_points.size(), gameplay_api::max_players);
    for (const SpawnPoint& spawn : map.spawn_points) {
        EXPECT_EQ(spawn_point_problem(map, spawn), std::nullopt);
        // Yaw turns -Z about +Y: (-sin, 0, -cos).
        const float length = std::sqrt((spawn.feet.x * spawn.feet.x) + (spawn.feet.z * spawn.feet.z));
        EXPECT_NEAR(-coresdk_math::sine(spawn.yaw), -spawn.feet.x / length, 1.0e-4F);
        EXPECT_NEAR(-coresdk_math::cosine(spawn.yaw), -spawn.feet.z / length, 1.0e-4F);
    }
}

TEST(ArenaLayout, NobodyCanSpawnInsideGeometryOutsideOrInTheAir) {
    const ArenaMap map = graybox_map();
    const auto problem = [&](const SpawnPoint& spawn) { return spawn_point_problem(map, spawn).value_or("accepted"); };
    for (const MapPiece& solid : map.pieces) {
        if (solid.kind != PieceKind::Floor) {
            EXPECT_TRUE(spawn_point_problem(map, at(solid.center().x, 0.0F, solid.center().z)).has_value())
                << solid.name;
        }
    }
    EXPECT_TRUE(has(problem(at(-8.5F, 0.0F, 2.5F)), "pillar_1"));
    // Only the character's radius reaches into the pillar.
    EXPECT_TRUE(has(problem(at(-7.8F, 0.0F, 2.5F)), "pillar_1"));
    EXPECT_TRUE(has(problem(at(0.0F, -0.5F, 26.0F)), "floor"));
    EXPECT_TRUE(has(problem(at(29.9F, 0.0F, 0.0F)), "outside"));
    EXPECT_TRUE(has(problem(at(40.0F, 0.0F, 0.0F)), "outside"));
    EXPECT_TRUE(has(problem(at(0.0F, 3.0F, 26.0F)), "does not stand"));
    EXPECT_TRUE(has(problem(at(std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F)), "finite"));
    // Standing on top of a platform is fine.
    EXPECT_EQ(spawn_point_problem(map, at(0.0F, 2.0F, -20.0F)), std::nullopt);
}

TEST(ArenaLayout, ABrokenMapListsWhatToFix) {
    ArenaMap map = graybox_map();
    map.spawn_points.resize(2);
    map.spawn_points.push_back(map.spawn_points[0]);
    map.pieces.push_back(map.pieces[0]);
    const std::string problems = joined(map);
    EXPECT_TRUE(has(problems, "`floor` is used twice")) << problems;
    EXPECT_TRUE(has(problems, "at least 8")) << problems;
    EXPECT_TRUE(has(problems, "overlaps an earlier one")) << problems;
}

TEST(ArenaLayout, EveryPickupSpotIsReachableGroundAndABadOneIsNamed) {
    ArenaMap map = graybox_map();
    EXPECT_TRUE(validate_map(map).empty());
    EXPECT_TRUE(std::ranges::any_of(map.pickup_spots, [](const auto& spot) { return spot.kind == "launcher"; }));
    map.pickup_spots[0].feet.y = 5.0F;
    const auto problems = validate_map(map);
    ASSERT_EQ(problems.size(), 1U);
    EXPECT_TRUE(has(problems[0], map.pickup_spots[0].name.c_str()));
}

TEST(ArenaAreas, TheTwoAreaTestMapIsValid) {
    EXPECT_EQ(joined(two_area_map()), "");
}

TEST(ArenaAreas, AMapWithAreasNeedsEverySpawnPointInsideOneAndASingleHome) {
    ArenaMap map = two_area_map();
    map.spawn_points.push_back(at(50.0F, 0.0F, 0.0F));
    map.pieces.push_back(box("gap_floor", PieceKind::Floor, Vec3(40.0F, -2.0F, -5.0F), Vec3(60.0F, 0.0F, 5.0F)));
    EXPECT_TRUE(has(joined(map), "is in no area")) << joined(map);
    map = two_area_map();
    map.areas[1].home = true;
    EXPECT_TRUE(has(joined(map), "2 home areas")) << joined(map);
    map = two_area_map();
    map.areas[0].rules.pvp = true;
    EXPECT_TRUE(has(joined(map), "cannot allow PvP")) << joined(map);
    map = two_area_map();
    map.areas[1].min.x = 10.0F;
    map.areas[1].min.y = -10.0F;
    EXPECT_TRUE(has(joined(map), "overlap")) << joined(map);
}

TEST(ArenaAreas, SpotsInsideGeometryAndPortalsToMissingAreasAreNamed) {
    ArenaMap map = two_area_map();
    map.monster_spots[0].feet = Vec3(101.0F, 0.0F, 0.0F);
    map.extraction_spots[0].feet = Vec3(101.0F, 0.0F, 1.0F);
    map.entry_portals[0].dungeon.value = "nowhere";
    const std::string problems = joined(map);
    EXPECT_TRUE(has(problems, "monster spot `rat`")) << problems;
    EXPECT_TRUE(has(problems, "extraction spot `exit`")) << problems;
    EXPECT_TRUE(has(problems, "leads to area `nowhere`")) << problems;
}

TEST(ArenaAreas, APortalIntoADungeonWithoutExactlyOneEntranceIsRefused) {
    ArenaMap map = two_area_map();
    map.dungeon_entrances.clear();
    EXPECT_TRUE(has(joined(map), "has 0 entrances")) << joined(map);
}

}  // namespace
}  // namespace retreat::modules_arena
