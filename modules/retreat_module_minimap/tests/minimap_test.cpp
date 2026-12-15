// The minimap with only the engine API and the contract libraries (port of tests/minimap/main.rs): where things land
// on the map, which walls are drawn, the character first, marks of its own area only, hidden without a character.
//
// Rust tests replaced: the_larger_side_fills_the_map_and_the_other_is_centered, walls_are_the_tall_boxes_that_touch_
// the_area, the_map_shows_the_marks_of_its_area_then_the_character_on_top.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_minimap/module.hpp"

namespace retreat::modules_minimap {
namespace {

using gameplay_api::Vec3;

gameplay_api::Area dungeon() {
    return gameplay_api::Area{.id = {.value = "dungeon"},
                              .name = "Dungeon",
                              .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                              .min = {470.0F, -25.0F},
                              .max = {530.0F, 25.0F},
                              .home = false};
}

TEST(MapPoint, TheLargerSideFillsTheMapAndTheOtherIsCentered) {
    const gameplay_api::Area area = dungeon();
    // 60 x 50 m: x fills 0..1, z is centered (from 5/60 to 55/60).
    EXPECT_EQ(map_point(area, {470.0F, 3.0F, -25.0F}), engine_api::UiVec2(0.0F, 5.0F / 60.0F));
    EXPECT_EQ(map_point(area, {530.0F, 0.0F, 25.0F}), engine_api::UiVec2(1.0F, 55.0F / 60.0F));
    EXPECT_EQ(map_point(area, {500.0F, 0.0F, 0.0F}), engine_api::UiVec2(0.5F, 0.5F));
}

TEST(Walls, AreTheTallBoxesThatTouchTheArea) {
    const gameplay_api::Area area = dungeon();
    const std::vector<WallBox> boxes{// The floor: its top is 0.
                                     {.center = {500.0F, -1.0F, 0.0F}, .half = {30.0F, 1.0F, 25.0F}},
                                     // A wall inside.
                                     {.center = {490.5F, 2.0F, -14.5F}, .half = {0.5F, 2.0F, 10.5F}},
                                     // A tall box in the city, far away.
                                     {.center = {0.0F, 2.0F, 0.0F}, .half = {5.0F, 2.0F, 5.0F}}};
    const auto walls = wall_rects(area, boxes, 0.5F, engine_api::SrgbColor::white());
    ASSERT_EQ(walls.size(), 1U);
    EXPECT_EQ(walls[0].min, map_point(area, {490.0F, 0.0F, -25.0F}));
}

class MinimapApp {
public:
    MinimapApp() {
        engine_api::add_ui_grid_contract(app);
        install_minimap(app);
        gameplay_api::Area city = dungeon();
        city.id = {.value = "city"};
        city.min = {-40.0F, -40.0F};
        city.max = {40.0F, 40.0F};
        city.home = true;
        city.rules.safe = true;
        city.rules.pvp = false;
        app.insert_resource(gameplay_api::MapAreas{.areas = {city, dungeon()}});
        app.insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
        EXPECT_TRUE(app.finish().has_value());
    }

    void mark(const std::string& name, gameplay_api::MarkerKind kind, Vec3 at) {
        const auto entity = app.world().spawn_named(name).value_or(engine_api::Entity{});
        app.world().add<gameplay_api::MapMarker>(entity, gameplay_api::MapMarker{.kind = kind});
        app.world().add<engine_api::NetPose>(entity, engine_api::NetPose{.translation = at});
    }

    [[nodiscard]] const engine_api::HudState& state() {
        return *app.world().resource<engine_api::UiHud>().widget(minimap_widget);
    }

    engine_api::App app;
};

TEST(Minimap, ShowsTheMarksOfItsAreaThenTheCharacterOnTop) {
    MinimapApp game;
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(game.state().visible) << "hidden while nobody plays";
    auto& world = game.app.world();
    const auto ada = world.spawn_named("ada").value_or(engine_api::Entity{});
    world.add<gameplay_api::PlayerId>(ada, gameplay_api::PlayerId{.value = 0});
    world.add<gameplay_api::PlayingCharacter>(
        ada, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    world.add<engine_api::Transform>(ada, engine_api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
    world.add<gameplay_api::InArea>(ada, gameplay_api::InArea{.area = {.value = "dungeon"}});
    const auto wall = world.spawn_named("wall").value_or(engine_api::Entity{});
    world.add<engine_api::PhysicsBody>(
        wall, engine_api::PhysicsBody{.kind = engine_api::PhysicsBodyKind::Fixed,
                                      .shape = engine_api::PhysicsShape::cuboid({0.5F, 2.0F, 10.0F}),
                                      .shape_offset = {}});
    world.add<engine_api::Transform>(wall, engine_api::Transform{.translation = {490.5F, 2.0F, -15.0F}});
    game.mark("entrance_1", gameplay_api::MarkerKind::EntrancePortal, {474.0F, 0.0F, 0.0F});
    game.mark("extraction_1", gameplay_api::MarkerKind::ExtractionPortal, {526.0F, 0.0F, 18.0F});
    game.mark("reveal_1", gameplay_api::MarkerKind::KillReveal, {510.0F, 0.0F, -5.0F});
    game.mark("entrance_2", gameplay_api::MarkerKind::EntrancePortal, {0.0F, 0.0F, 0.0F});
    game.app.run_schedule(engine_api::Schedule::Update);
    const engine_api::HudState state = game.state();
    EXPECT_TRUE(state.visible);
    EXPECT_EQ(state.map.rects.size(), 1U) << "one wall";
    ASSERT_EQ(state.map.markers.size(), 4U) << "self and the three dungeon marks, not the city's";
    EXPECT_EQ(state.map.markers[3].at, engine_api::UiVec2(0.5F, 0.5F)) << "the character last, on top";
    const MinimapConfig config;
    EXPECT_EQ(state.map.markers[0].color, config.entrance_mark.second);
    EXPECT_EQ(state.map.markers[1].color, config.extraction_mark.second);
    EXPECT_EQ(state.map.markers[2].color, config.kill_reveal_mark.second);
    EXPECT_LT(config.kill_reveal_mark.first, config.self_mark.first) << "a kill reveal is a small, faint mark";
    // Item windows open: the map makes room for them.
    world.resource<engine_api::UiGrids>().set_view(
        "bag", engine_api::UiGridView{.title = "Bag", .columns = 2, .rows = 2, .drop_command = "bag.put"});
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(game.state().visible);
}

TEST(Config, AnEmptyMapIsRefused) {
    engine_api::App app;
    app.insert_resource(MinimapConfig{.size = 0.0F});
    EXPECT_THROW(install_minimap(app), engine_api::FatalError);
}

}  // namespace
}  // namespace retreat::modules_minimap
