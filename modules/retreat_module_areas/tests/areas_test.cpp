// The areas module with only the contract (the engine's real sets are declared by the harness). Replaces the Rust tests
// of `retreat_module_areas/tests/areas/main.rs` that need an app:
//   every_character_gets_exactly_one_area                       -> EveryCharacterGetsExactlyOneArea
//   moving_puts_the_character_at_a_spawn_point_of_the_other_area -> MovingPutsTheCharacterAtASpawnPoint...
//   everything_in_the_world_gets_its_area_as_interest_zone_...   -> EverythingInTheWorldGetsItsAreaAsInterestZone...
//   fixed_pieces_inside_an_area_get_its_zone_...                 -> FixedPiecesInsideAnAreaGetItsZone...
//   where_the_game_is_decided_home_and_every_characters_area_... -> WhereTheGameIsDecidedHomeAndEvery...
//   turning_zones_off_leaves_every_piece_present                 -> TurningZonesOffLeavesEveryPiecePresent
//   the_solo_players_character_decides_the_art_zones_...         -> TheSoloPlayersCharacterDecidesTheArtZones...
// New in C++: the area name widget, the test travel panel, areas.list and the areas.* error texts.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "harness.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/gate.hpp"

namespace retreat::modules_areas {
namespace {

using gameplay_api::Vec3;
using testing::AreasApp;

[[nodiscard]] std::optional<AreaIdSet> only(std::initializer_list<std::string> zones) {
    return AreaIdSet(zones);
}

TEST(Areas, EveryCharacterGetsExactlyOneArea) {
    AreasApp test;
    const auto in_city = test.character(1, {2.0F, 0.0F, 2.0F});
    const auto in_cave = test.character(2, {100.0F, 0.0F, 3.0F});
    test.tick();
    test.tick();
    EXPECT_EQ(test.area_of(in_city), "city");
    EXPECT_EQ(test.area_of(in_cave), "cave");
    EXPECT_EQ(test.error_of("assert.area 2 cave"), "");
    EXPECT_NE(test.error_of("assert.area 1 cave").find("is in area `city`, expected `cave`"), std::string::npos);
    EXPECT_EQ(test.error_of("assert.area player_2 cave"), "") << "a body name works too";
    EXPECT_NE(test.error_of("assert.area 9 cave").find("`9` has no character"), std::string::npos);
}

TEST(Areas, MovingPutsTheCharacterAtASpawnPointOfTheOtherArea) {
    AreasApp test;
    const auto body = test.character(1, {2.0F, 0.0F, 2.0F});
    test.tick();
    EXPECT_EQ(test.error_of("areas.move 1 cave"), "");
    const gameplay_api::CharacterSize size;
    const auto* teleport = test.app.world().try_get<const engine_api::PhysicsTeleport>(body);
    ASSERT_NE(teleport, nullptr) << "teleported";
    EXPECT_EQ(teleport->position, size.center({100.0F, 0.0F, 0.0F}));
    EXPECT_EQ(test.area_of(body), "cave");
    EXPECT_EQ(test.app.world().get<gameplay_api::LookAngles>(body).yaw, 1.0F);
    // The physics step has not moved the body yet; the pending teleport already counts.
    test.tick();
    EXPECT_EQ(test.error_of("assert.area 1 cave"), "");
    EXPECT_NE(test.error_of("areas.move 1 moon").find("no area `moon`; areas: city, cave"), std::string::npos);
    EXPECT_NE(test.error_of("areas.move 9 city").find("player 9 has no character"), std::string::npos);
    EXPECT_EQ(test.error_of("areas.list"), "");
}

TEST(Areas, MovingToAnAreaWithoutASpawnPointSaysWhatToAdd) {
    AreasApp test;
    test.character(1, {2.0F, 0.0F, 2.0F});
    test.app.world().resource<gameplay_api::SpawnPoints>().points.pop_back();
    EXPECT_NE(
        test.error_of("areas.move 1 cave").find("area `cave` has no spawn point to arrive at; add one to the map"),
        std::string::npos);
}

TEST(Areas, EverythingInTheWorldGetsItsAreaAsInterestZoneAndPlayersAreViewers) {
    AreasApp test;
    const auto ada = test.character(0, {100.0F, 0.0F, 0.0F});
    const auto loot = test.app.world().spawn_named("loot_a").value();
    test.app.world().add<engine_api::NetPose>(loot, engine_api::NetPose{.translation = {1.0F, 0.0F, 1.0F}});
    test.app.world().add<engine_api::Transform>(loot, engine_api::Transform{.translation = {1.0F, 0.0F, 1.0F}});
    test.tick();
    auto& world = test.app.world();
    EXPECT_EQ(world.get<engine_api::NetInterestZone>(ada).zone, "cave");
    EXPECT_EQ(world.get<engine_api::NetViewer>(ada).client_id, 0U);
    EXPECT_EQ(world.get<engine_api::NetInterestZone>(loot).zone, "city");
    EXPECT_FALSE(world.has<engine_api::NetViewer>(loot));
    EXPECT_EQ(world.resource<engine_api::NetInterestRadius>().radius, std::optional<float>(60.0F));
}

TEST(Areas, AnEntityThatMovesToAnotherAreaChangesItsZone) {
    AreasApp test;
    const auto ada = test.character(1, {0.0F, 0.0F, 0.0F});
    test.tick();
    EXPECT_EQ(test.app.world().get<engine_api::NetInterestZone>(ada).zone, "city");
    EXPECT_EQ(test.error_of("areas.move 1 cave"), "");
    test.tick();
    EXPECT_EQ(test.app.world().get<engine_api::NetInterestZone>(ada).zone, "cave");
}

TEST(Areas, ARemovedEntityKeepsItsLastZone) {
    AreasApp test;
    const auto ada = test.character(1, {0.0F, 0.0F, 0.0F});
    test.tick();
    test.app.world().add<engine_api::RemoveNetEntity>(ada);
    test.app.world().remove<gameplay_api::InArea>(ada);
    test.app.world().get<engine_api::Transform>(ada).translation = {100.0F, 1.0F, 0.0F};
    test.tick();
    EXPECT_EQ(test.app.world().get<engine_api::NetInterestZone>(ada).zone, "city");
}

TEST(Areas, TheAreaNameShowsForThisMachinesPlayerOnly) {
    AreasApp test;
    test.character(1, {0.0F, 0.0F, 0.0F});
    test.character(2, {100.0F, 0.0F, 0.0F});
    test.app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 2}});
    test.tick();
    test.frame();
    const auto* widget = test.app.world().resource<engine_api::UiHud>().widget(area_name_widget);
    ASSERT_NE(widget, nullptr);
    EXPECT_EQ(widget->text, "Cave (PvP)");
    EXPECT_TRUE(widget->visible);
    test.app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 1}});
    test.frame();
    EXPECT_EQ(test.app.world().resource<engine_api::UiHud>().widget(area_name_widget)->text, "City (safe)");
    test.app.world().insert_resource(gameplay_api::SoloPlayer{});
    test.frame();
    EXPECT_FALSE(test.app.world().resource<engine_api::UiHud>().widget(area_name_widget)->visible);
}

TEST(Areas, TheTestTravelPanelAppearsWhileAPlayerPlaysAndTravelMovesTheSender) {
    AreasConfig config;
    config.test_travel = {{"Cave", "cave"}, {"City", "city"}};
    AreasApp test(config);
    EXPECT_FALSE(test.app.world().resource<engine_api::UiPanels>().is_visible(travel_panel));
    const auto* panel = test.app.world().resource<engine_api::UiPanels>().panel(travel_panel);
    ASSERT_NE(panel, nullptr);
    ASSERT_EQ(panel->entries.size(), 2U);
    EXPECT_EQ(panel->entries[1].command_line, "areas.travel_test city");
    const auto body = test.character(1, {0.0F, 0.0F, 0.0F});
    test.app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 1}});
    EXPECT_EQ(test.error_of("areas.travel_test cave"), "") << "a game without a network decides for the sender";
    EXPECT_EQ(test.area_of(body), "cave");
}

TEST(Areas, WithoutTestTravelThereIsNoTravelCommand) {
    AreasApp test;
    EXPECT_NE(test.error_of("areas.travel_test cave"), "");
}

[[nodiscard]] std::string zone_of(AreasApp& test, engine_api::Entity entity) {
    const auto* zone = test.app.world().try_get<const engine_api::MapZone>(entity);
    return zone == nullptr ? std::string{} : zone->zone;
}

TEST(MapZones, FixedPiecesInsideAnAreaGetItsZoneAndPiecesOutsideStayUntagged) {
    AreasConfig config;
    config.unload_unneeded_areas = true;
    AreasApp test(config);
    const auto city_floor = test.floor("city_floor", {0.0F, -0.5F, 0.0F});
    const auto cave_floor = test.floor("cave_floor", {100.0F, -0.5F, 0.0F});
    const auto road = test.floor("road", {50.0F, -0.5F, 0.0F});
    test.tick();
    EXPECT_EQ(zone_of(test, city_floor), "city");
    EXPECT_EQ(zone_of(test, cave_floor), "cave");
    EXPECT_EQ(zone_of(test, road), "");
}

TEST(MapZones, WhereTheGameIsDecidedHomeAndEveryCharactersAreaAreNeeded) {
    AreasConfig config;
    config.unload_unneeded_areas = true;
    AreasApp test(config);
    test.tick();
    EXPECT_EQ(test.app.world().resource<engine_api::ActiveMapZones>().only, only({"city"}));
    const auto hero = test.character(1, {0.0F, 0.0F, 0.0F});
    test.tick();
    EXPECT_EQ(test.app.world().resource<engine_api::ActiveMapZones>().only, only({"city"}));
    // A pending teleport into the cave needs the cave in the same tick (its floor is there for the arrival).
    test.app.world().add<engine_api::PhysicsTeleport>(hero,
                                                      engine_api::PhysicsTeleport{.position = {100.0F, 0.9F, 0.0F}});
    test.tick();
    EXPECT_EQ(test.app.world().resource<engine_api::ActiveMapZones>().only, only({"cave", "city"}));
}

TEST(MapZones, AMovingBodyKeepsItsAreaNeededForItsFloor) {
    AreasConfig config;
    config.unload_unneeded_areas = true;
    AreasApp test(config);
    const auto monster = test.app.world().spawn_named("monster").value();
    test.app.world().add<engine_api::Transform>(monster, engine_api::Transform{.translation = {100.0F, 1.0F, 0.0F}});
    test.app.world().add<engine_api::PhysicsBody>(monster, engine_api::PhysicsBody::dynamic_cube(1.0F));
    test.tick();
    EXPECT_EQ(test.app.world().resource<engine_api::ActiveMapZones>().only, only({"cave", "city"}));
}

TEST(MapZones, AClientNeedsOnlyItsOwnCharactersArea) {
    AreasConfig config;
    config.unload_unneeded_areas = true;
    AreasApp test(config);
    test.app.world().resource<engine_api::NetInputQueue>().accepting = true;
    test.app.world().insert_resource(engine_api::NetLocalClient{.client_id = 1});
    test.character(1, {100.0F, 0.0F, 0.0F});
    test.character(2, {0.0F, 0.0F, 0.0F});
    test.tick();
    EXPECT_EQ(test.app.world().resource<engine_api::ActiveMapZones>().only, only({"cave"}));
}

TEST(MapZones, TurningZonesOffLeavesEveryPiecePresent) {
    AreasApp test;
    const auto cave_floor = test.floor("cave_floor", {100.0F, -0.5F, 0.0F});
    test.tick();
    EXPECT_EQ(zone_of(test, cave_floor), "");
    EXPECT_FALSE(test.app.world().has_resource<engine_api::ActiveMapZones>());
}

TEST(ArtZones, TheSoloPlayersCharacterDecidesTheArtZonesFromItsAreaAndTheGatesNearIt) {
    AreasConfig config;
    config.stream_area_art = true;
    config.art_preload_radius = 5.0F;
    AreasApp test(config);
    const auto gate = test.app.world().spawn_named("gate_1").value();
    test.app.world().add<engine_api::Transform>(gate, engine_api::Transform{.translation = {0.0F, 0.0F, -8.0F}});
    test.app.world().add<gameplay_api::EntryGate>(
        gate, gameplay_api::EntryGate{
                  .dungeon = {"cave"}, .shown_rank = gameplay_api::GateRank::E, .reach = 2.0F, .cleared = false});
    const auto wanted = [&] { return test.app.world().resource<engine_api::WantedArtZones>().only; };
    const auto required = [&] { return test.app.world().resource<engine_api::RequiredArtZones>().zones; };
    test.frame();
    EXPECT_EQ(wanted(), AreaIdSet({"city"}));
    EXPECT_TRUE(required().empty());
    test.app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 1}});
    const auto body = test.character(1, {0.0F, 0.0F, 5.0F});
    test.frame();
    EXPECT_EQ(wanted(), AreaIdSet({"city"}));
    EXPECT_EQ(required(), AreaIdSet({"city"}));
    const gameplay_api::CharacterSize size;
    test.app.world().get<engine_api::Transform>(body).translation = size.center({0.0F, 0.0F, -5.0F});
    test.frame();
    EXPECT_EQ(wanted(), AreaIdSet({"cave", "city"}));
    test.app.world().get<engine_api::Transform>(body).translation = size.center({100.0F, 0.0F, 0.0F});
    test.frame();
    EXPECT_EQ(wanted(), AreaIdSet({"cave"}));
    EXPECT_EQ(required(), AreaIdSet({"cave"}));
}

}  // namespace
}  // namespace retreat::modules_areas
