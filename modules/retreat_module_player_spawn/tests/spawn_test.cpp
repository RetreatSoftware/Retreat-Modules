// Replaces the tests of `crates/retreat_module_player_spawn/tests/player_spawn/main.rs`.
#include <algorithm>
#include <cmath>
#include <format>

#include "fixture.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_module_player_spawn/characters.hpp"

namespace retreat::modules_player_spawn::test {
namespace {

void expect_character(api::World& world, const std::string& name, std::uint32_t player, Vec3 position, float yaw) {
    const auto entity = world.find_by_name(name);
    ASSERT_TRUE(entity.has_value()) << name;
    EXPECT_EQ(world.get<const PlayerId>(entity.value_or(api::Entity{})).value, player);
    const Vec3 at = world.get<const api::Transform>(entity.value_or(api::Entity{})).translation;
    EXPECT_EQ(at.x, position.x);
    EXPECT_EQ(at.y, position.y);
    EXPECT_EQ(at.z, position.z);
    EXPECT_EQ(world.get<const gameplay_api::LookAngles>(entity.value_or(api::Entity{})).yaw, yaw);
    EXPECT_EQ(world.get<const api::PhysicsBody>(entity.value_or(api::Entity{})).kind, api::PhysicsBodyKind::Character);
}

TEST(PlayerSpawn, JoinedClientsGetCharactersOnDifferentPointsFacingTheirWay) {
    Fixture f;
    f.joined(1);
    f.joined(0);
    f.tick();
    expect_character(f.world(), "player_0", 0, {0.0F, 0.9F, 20.0F}, 1.0F);
    expect_character(f.world(), "player_1", 1, {0.0F, 0.9F, -20.0F}, -1.0F);
    f.tick();
    f.ok("assert.spawn_count 2");
    EXPECT_FALSE(f.world().resource<gameplay_api::SoloPlayer>().player.has_value());
}

TEST(PlayerSpawn, AClientThatLeavesLosesItsCharacter) {
    Fixture f;
    f.joined(0);
    f.tick();
    f.left(0);
    f.tick();
    const auto body = f.world().find_by_name("player_0");
    ASSERT_TRUE(body.has_value());
    EXPECT_TRUE(f.world().has<api::RemovePhysicsBody>(body.value_or(api::Entity{})));
    f.ok("assert.spawn_count 0");
}

TEST(PlayerSpawn, SoloSpawnsAndMarksThisMachinesPlayer) {
    Fixture f;
    f.ok("spawn.solo 0");
    EXPECT_EQ(f.world().resource<gameplay_api::SoloPlayer>().player, PlayerId{.value = 0});
    EXPECT_NE(f.error_of("spawn.solo 1").find("already the solo player"), std::string::npos);
    f.ok("spawn.leave 0");
    EXPECT_FALSE(f.world().resource<gameplay_api::SoloPlayer>().player.has_value());
}

TEST(PlayerSpawn, RefusalsSayWhy) {
    Fixture f;
    f.ok("spawn.join 1");
    EXPECT_NE(f.error_of("spawn.join 1").find("already exists"), std::string::npos);
    EXPECT_NE(f.error_of("spawn.leave 5").find("no player 5"), std::string::npos);
    EXPECT_NE(f.error_of("assert.spawn_count 3").find("there are 1 players"), std::string::npos);
    for (std::size_t id = 2; id <= gameplay_api::max_players; ++id) {
        f.ok(std::format("spawn.join {}", id));
    }
    EXPECT_NE(f.error_of("spawn.join 99").find("already 8 players"), std::string::npos);
    f.world().resource<gameplay_api::SpawnPoints>().points.clear();
    f.ok("spawn.leave 1");
}

TEST(PlayerSpawn, MaxBodiesRaisesTheNumberOfCharactersAtOnce) {
    Fixture f({.max_bodies = 40});
    for (int id = 1; id <= 40; ++id) {
        f.ok(std::format("spawn.join {}", id));
    }
    EXPECT_NE(f.error_of("spawn.join 41").find("already 40 players"), std::string::npos);
}

TEST(PlayerSpawn, WithoutAMapNobodySpawns) {
    Fixture f;
    f.world().resource<gameplay_api::SpawnPoints>().points.clear();
    EXPECT_NE(f.error_of("spawn.join 1").find("load a map first"), std::string::npos);
}

SpawnPoint point(float x, float z) {
    return {.feet = {x, 0.0F, z}, .yaw = 0.5F};
}

void expect_place(const std::optional<SpawnPoint>& place, const SpawnPoint& expected) {
    ASSERT_TRUE(place.has_value());
    const SpawnPoint found = place.value_or(SpawnPoint{});
    EXPECT_EQ(found.feet.x, expected.feet.x);
    EXPECT_EQ(found.feet.z, expected.feet.z);
    EXPECT_EQ(found.yaw, expected.yaw);
}

TEST(SavedCharacters, ACharacterEntersWhereItWasSavedIfThatIsStillAPlaceOfTheMap) {
    const std::vector<SpawnPoint> points{point(0.0F, 20.0F), point(0.0F, -20.0F), point(100.0F, 0.0F)};
    const auto areas = city();
    expect_place(entry_place(point(3.0F, 4.0F), areas, points, {}), point(3.0F, 4.0F));
    // Saved outside every area (the map changed): the home area's spawn point farthest from others.
    const std::vector<Vec3> occupied{{0.0F, 0.0F, 19.0F}};
    expect_place(entry_place(point(500.0F, 0.0F), areas, points, occupied), point(0.0F, -20.0F));
    // A new character starts in the home area, never at the point outside it.
    expect_place(entry_place(std::nullopt, areas, points, {}), point(0.0F, 20.0F));
    const SpawnPoint broken{.feet = {std::nanf(""), 0.0F, 0.0F}, .yaw = 0.0F};
    expect_place(entry_place(broken, areas, points, {}), point(0.0F, 20.0F));
    EXPECT_FALSE(entry_place(std::nullopt, {}, {}, {}).has_value());
}

TEST(SavedCharacters, JoiningSpawnsNothingUntilACharacterEntersAndItCarriesThatCharacter) {
    Crawler f;
    f.joined(3);
    f.tick();
    f.ok("assert.spawn_count 0");
    f.enter(3);
    f.ok("assert.spawn_count 1");
    const api::Entity body = f.body();
    EXPECT_EQ(f.world().get<const PlayerId>(body).value, 3U);
    EXPECT_EQ(f.world().get<const PlayingCharacter>(body).id.value, "alice-1");
    EXPECT_EQ(f.world().find_by_name("character_alice-1_1").value_or(api::Entity{}), body);
}

TEST(SavedCharacters, LoggingOutSavesThePlaceAndTheNextEntryStartsThere) {
    Crawler f;
    f.enter(3);
    const api::Entity entity = f.body();
    const auto size = f.world().resource<const gameplay_api::CharacterSize>();
    // The character walked somewhere and turned.
    f.world().get<api::Transform>(entity).translation = size.center({7.0F, 0.0F, -3.0F});
    f.world().get<gameplay_api::LookAngles>(entity).yaw = 2.0F;
    gameplay_api::write_message(f.world(), gameplay_api::CharacterLeft{.player = {.value = 3}, .character = bob().id});
    f.tick();
    EXPECT_TRUE(f.world().has<api::RemovePhysicsBody>(entity));
    EXPECT_EQ(f.saved(), R"src({"feet":[7.0,0.0,-3.0],"yaw":2.0})src");
    // Back in at once (the old body keeps its name for the rollback window; the new one is numbered).
    f.enter(3);
    const api::Entity again = f.body();
    const Vec3 feet = size.feet(f.world().get<const api::Transform>(again).translation);
    EXPECT_EQ(feet.x, 7.0F);
    EXPECT_EQ(feet.z, -3.0F);
    EXPECT_EQ(f.world().get<const gameplay_api::LookAngles>(again).yaw, 2.0F);
}

TEST(SavedCharacters, ADisconnectSavesAndRemovesAtOnceButATakeoverKeepsTheBody) {
    Crawler f;
    f.enter(3);
    const api::Entity entity = f.body();
    // A takeover: connection 3 closed because 5 logged in as the same player, in one tick.
    f.left(3);
    f.world().resource<api::TickMessages<api::NetClientRejoined>>().write({.client_id = 5, .previous_client_id = 3});
    f.tick();
    EXPECT_EQ(f.body(), entity) << "the same body";
    EXPECT_EQ(f.world().get<const PlayerId>(entity).value, 5U);
    EXPECT_EQ(f.saved(), "");
    // A plain disconnect: saved and gone.
    f.left(5);
    f.tick();
    EXPECT_TRUE(f.world().has<api::RemovePhysicsBody>(entity));
    EXPECT_NE(f.saved(), "");
}

TEST(SavedCharacters, PlayedCharactersAreSavedEveryAutosavePeriod) {
    Crawler f(0.25F);
    f.enter(3);
    EXPECT_EQ(f.saved(), "");
    // 0.25 s at 1/64 s a tick is 16 ticks.
    for (int i = 0; i < 16; ++i) {
        f.tick();
    }
    EXPECT_NE(f.saved(), "");
}

}  // namespace
}  // namespace retreat::modules_player_spawn::test
