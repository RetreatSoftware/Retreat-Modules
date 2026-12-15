// Replaces the Rust tests of crates/retreat_module_arena/tests/arena/load.rs.
#include <gtest/gtest.h>

#include <cstddef>
#include <stdexcept>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_assets/assets.hpp"
#include "retreat_module_arena/module.hpp"
#include "two_area_map.hpp"

namespace retreat::modules_arena {
namespace {

bool has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    Harness() {
        install_arena(app);
    }
    std::size_t pieces() {
        std::size_t count = 0;
        world().for_each_named_in_name_order<ArenaPiece>([&](engine_api::Entity, const ArenaPiece&) { ++count; });
        return count;
    }
};

TEST(ArenaLoad, BuildsEveryPieceAsAFixedBoxWhereTheMapSays) {
    Harness game;
    EXPECT_TRUE(game.world().resource<gameplay_api::SpawnPoints>().points.empty());
    ASSERT_EQ(game.run("arena.load graybox"), "");
    const ArenaMap map = graybox_map();
    EXPECT_EQ(game.pieces(), map.pieces.size());
    for (const MapPiece& piece : map.pieces) {
        const auto entity = game.world().find_by_name(piece_entity_name(piece.name)).value_or(engine_api::Entity{});
        ASSERT_TRUE(game.world().has<engine_api::PhysicsBody>(entity)) << piece.name;
        const auto& body = game.world().get<engine_api::PhysicsBody>(entity);
        EXPECT_EQ(body.kind, engine_api::PhysicsBodyKind::Fixed);
        EXPECT_EQ(body.shape.type, engine_api::PhysicsShapeType::Cuboid);
        EXPECT_EQ(body.shape.half_extents, piece.size() * 0.5F);
        EXPECT_EQ(game.world().get<engine_api::Transform>(entity).translation, piece.center());
        EXPECT_TRUE(game.world().has<engine_assets::MeshRenderer>(entity));
    }
    EXPECT_EQ(game.world().resource<gameplay_api::SpawnPoints>().points, map.spawn_points);
    EXPECT_EQ(game.world().resource<LoadedArena>().id, "graybox");
    EXPECT_TRUE(game.world().resource<gameplay_api::MapAreas>().areas.empty()) << "the arena has no areas";
}

TEST(ArenaLoad, AMapAGameAddsLoadsAndPublishesItsAreas) {
    Harness game;
    add_arena_map(game.app, "two_areas", &two_area_map);
    ASSERT_EQ(game.run("arena.load two_areas"), "");
    const auto& areas = game.world().resource<gameplay_api::MapAreas>().areas;
    ASSERT_EQ(areas.size(), 2U);
    EXPECT_EQ(areas[0].id.value, "city");
    EXPECT_EQ(areas[1].id.value, "dungeon");
    EXPECT_EQ(game.pieces(), two_area_map().pieces.size());
}

TEST(ArenaLoad, AGameMapAddedBeforeTheInstallIsKeptBesideTheGraybox) {
    engine_api::App app;
    add_arena_map(app, "two_areas", &two_area_map);
    install_arena(app);
    EXPECT_EQ(app.world().resource<ArenaMaps>().ids(), "graybox, two_areas");
}

TEST(ArenaLoad, AMapIdCanBeAddedOnlyOnce) {
    Harness game;
    EXPECT_THROW(add_arena_map(game.app, "graybox", &two_area_map), std::invalid_argument);
}

TEST(ArenaLoad, AnUnknownMapNamesTheKnownOnesAndBuildsNothing) {
    Harness game;
    const std::string error = game.run("arena.load castle");
    EXPECT_TRUE(has(error, "known maps: graybox")) << error;
    EXPECT_TRUE(has(error, "add_arena_map")) << error;
    EXPECT_EQ(game.pieces(), 0U);
}

TEST(ArenaLoad, ASecondLoadIsRefused) {
    Harness game;
    ASSERT_EQ(game.run("arena.load graybox"), "");
    const std::size_t before = game.pieces();
    EXPECT_TRUE(has(game.run("arena.load graybox"), "already loaded"));
    EXPECT_EQ(game.pieces(), before);
}

TEST(ArenaLoad, ATakenNameIsRefusedBeforeAnythingIsBuilt) {
    Harness game;
    ASSERT_TRUE(game.world().spawn_named("arena/pillar_1").has_value());
    EXPECT_TRUE(has(game.run("arena.load graybox"), "arena/pillar_1"));
    EXPECT_EQ(game.pieces(), 0U);
}

}  // namespace
}  // namespace retreat::modules_arena
