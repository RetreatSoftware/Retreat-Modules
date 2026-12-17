// Replaces the tests of `tests/player_spawn/linger.rs` and the unit test of `linger.rs`: a body left in a dungeon
// stays a while, vulnerable; logging in takes it back; surviving the linger is a safe extraction to the city.
#include "retreat_module_player_spawn/linger.hpp"

#include "fixture.hpp"
#include "retreat_gameplay_api/expedition.hpp"

namespace retreat::modules_player_spawn::test {
namespace {

// Bob plays and stands in the dungeon at (130, 0, 5); the linger is 2 s.
struct Dungeon : Crawler {
    api::Entity bob_body;

    Dungeon() {
        add_dungeon();
        enter(3);
        bob_body = body();
        world().get<api::Transform>(bob_body).translation = {130.0F, 0.9F, 5.0F};
        world().add<gameplay_api::InArea>(bob_body, gameplay_api::InArea{.area = {.value = "dungeon"}});
    }
    void add_dungeon() {
        auto areas = city();
        areas.areas.push_back(area("dungeon", false, 100.0F, 160.0F, false));
        world().insert_resource(areas);
        world().resource<PlayerSpawnConfig>().linger_seconds = 2.0F;
    }
    void leave() {
        left(3);
        tick();
    }
    [[nodiscard]] bool is_removed() {
        return world().has<api::RemovePhysicsBody>(bob_body);
    }
};

TEST(Linger, ABodyLeftInADungeonLingersAndLoggingInTakesItBack) {
    Dungeon f;
    f.leave();
    EXPECT_FALSE(f.is_removed()) << "the body stays";
    EXPECT_TRUE(f.world().has<gameplay_api::Lingering>(f.bob_body));
    EXPECT_GE(f.world().get<const PlayerId>(f.bob_body).value, lingering_player_base) << "no client plays it";
    EXPECT_EQ(f.saved(), R"src({"feet":[130.0,0.0,5.0],"yaw":1.0})src") << "saved where it stands";
    // The player comes back (a new connection) and plays Bob again: the same body, where it stands.
    f.enter(7);
    EXPECT_EQ(f.world().get<const PlayerId>(f.bob_body).value, 7U);
    EXPECT_FALSE(f.world().has<gameplay_api::Lingering>(f.bob_body));
    EXPECT_EQ(f.world().get<const api::Transform>(f.bob_body).translation.x, 130.0F);
    EXPECT_EQ(f.body(), f.bob_body) << "no second body";
}

TEST(Linger, ATestSetsAShorterLingerForTheLingersThatStartAfter) {
    Dungeon f;
    f.ok("spawn.set_linger_seconds 0.5");
    EXPECT_NE(f.error_of("spawn.set_linger_seconds -1"), "");
    EXPECT_NE(f.error_of("spawn.set_linger_seconds nan"), "");
    f.leave();
    // Half a second at 64 ticks a second, not the two the dungeon set up.
    for (int i = 0; i < 40; ++i) {
        f.tick();
    }
    EXPECT_TRUE(f.is_removed()) << "gone after 0.5 s";
}

TEST(Linger, SurvivingTheLingerIsASafeExtractionToTheCity) {
    Dungeon f;
    f.leave();
    for (int i = 0; i < 140; ++i) {
        f.tick();
    }
    EXPECT_TRUE(f.is_removed()) << "gone after 2 s";
    // Saved at a city spawn point (the home area's), so the next login is in the city.
    const std::string saved = f.saved();
    EXPECT_TRUE(saved.starts_with(R"src({"feet":[0.0,0.0,20.0])src") ||
                saved.starts_with(R"src({"feet":[0.0,0.0,-20.0])src"))
        << saved;
}

TEST(Linger, ABodySentToTheCityWhileLingeringLeavesAtOnce) {
    Dungeon f;
    f.leave();
    // Killed: death return put it in the city.
    f.world().get<api::Transform>(f.bob_body).translation = {0.0F, 0.9F, 20.0F};
    f.world().add<gameplay_api::InArea>(f.bob_body, gameplay_api::InArea{.area = {.value = "city"}});
    f.tick();
    EXPECT_TRUE(f.is_removed());
    EXPECT_EQ(f.saved(), R"src({"feet":[0.0,0.0,20.0],"yaw":1.0})src");
}

TEST(Linger, InTheCityABodyLeavesAtOnce) {
    Crawler f;
    f.enter(3);
    const api::Entity body = f.body();
    f.left(3);
    f.tick();
    EXPECT_TRUE(f.world().has<api::RemovePhysicsBody>(body));
    EXPECT_FALSE(f.world().has<gameplay_api::Lingering>(body));
}

TEST(Linger, LoggingOutInADungeonLingersToo) {
    Dungeon f;
    gameplay_api::write_message(f.world(), gameplay_api::CharacterLeft{.player = {.value = 3}, .character = bob().id});
    f.tick();
    EXPECT_TRUE(f.world().has<gameplay_api::Lingering>(f.bob_body)) << "no escape by logging out";
}

// DC4: the gate's `close_gate` finds everyone in a dungeon with `for_each_named_in_name_order<PlayerId, InArea>` (Rust:
// every `PlayerId` body). That is the same set only while every body that carries a `PlayerId` is a named entity: a
// played body, a lingering one, and one taken over by a new connection. An unnamed body would stay behind in a closed
// dungeon.
TEST(Linger, EveryBodyWithAPlayerIdIsNamedSoAClosingGateFindsIt) {
    Dungeon f;
    const auto named_player_bodies = [&f]() {
        std::size_t named = 0;
        f.world().for_each_named_in_name_order<const PlayerId, const gameplay_api::InArea>(
            [&named](api::Entity, const PlayerId&, const gameplay_api::InArea&) { ++named; });
        return named;
    };
    EXPECT_EQ(f.world().count<PlayerId>(), 1U);
    EXPECT_EQ(named_player_bodies(), 1U) << "a played body in the dungeon";
    f.leave();
    ASSERT_TRUE(f.world().has<gameplay_api::Lingering>(f.bob_body));
    EXPECT_EQ(f.world().count<PlayerId>(), 1U);
    EXPECT_EQ(named_player_bodies(), 1U) << "a lingering body in the dungeon";
    f.enter(7);
    EXPECT_EQ(f.world().count<PlayerId>(), 1U);
    EXPECT_EQ(named_player_bodies(), 1U) << "the same body after a new connection took it back";
}

TEST(Linger, WithoutLingerTimeABodyLeavesAtOnceEverywhere) {
    Dungeon f;
    f.world().resource<PlayerSpawnConfig>().linger_seconds = 0.0F;
    f.leave();
    EXPECT_TRUE(f.is_removed());
}

TEST(LingerRules, OnlyBodiesOutsideSafeAreasLingerAndTheirIdsReachNoClient) {
    const gameplay_api::MapAreas areas{
        .areas = {area("city", true, -10.0F, 10.0F, true), area("dungeon", false, 100.0F, 160.0F, false)}};
    const gameplay_api::InArea in_city{.area = {.value = "city"}};
    const gameplay_api::InArea in_dungeon{.area = {.value = "dungeon"}};
    EXPECT_FALSE(lingers_in(areas, &in_city));
    EXPECT_TRUE(lingers_in(areas, &in_dungeon));
    EXPECT_FALSE(lingers_in(areas, nullptr));
    EXPECT_FALSE(lingers_in({}, &in_dungeon));
    EXPECT_GE(lingering_player_id(1).value, lingering_player_base);
    EXPECT_NE(lingering_player_id(1).value, lingering_player_id(2).value);
}

}  // namespace
}  // namespace retreat::modules_player_spawn::test
