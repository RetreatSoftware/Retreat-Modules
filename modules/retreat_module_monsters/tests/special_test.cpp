// A kind's special on a marked spot (the Ironclaw Mole's Burrowing Ambush in little): a player in its band starts it,
// the player's feet are marked and stay marked when the player moves, the monster turns intangible and is moved to the
// mark while hidden, the hit lands on the mark exactly at its hit time (not one tick before), then it recovers and
// waits its cooldown; a basic swipe commits its aim; a Cave-In marks several players, hits each spot's players once,
// and a side-step dodges it; a wall between an extra spot and a player inside its circle shields the player. Replaces
// these Rust tests of tests/monsters/special.rs, one each:
// a_player_in_its_band_is_marked_and_the_hit_lands_on_the_mark_at_its_hit_time,
// a_player_who_leaves_the_marked_circle_is_safe,
// it_recovers_then_swipes_in_reach_and_waits_its_cooldown_before_the_next_special,
// a_committed_swipe_does_not_turn_through_its_wind_up,
// a_cave_in_marks_the_players_in_range_hits_every_spot_once_and_a_side_step_dodges_it,
// invalid_special_data_is_reported, a_cave_in_extra_spot_hits_a_player_in_its_circle_unless_a_wall_stands_between.
// (the_cracked_telegraph_shows_on_the_mark_from_the_start_to_the_hit is in marks_test.cpp.)
#include <algorithm>

#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "specials.hpp"

namespace retreat::modules_monsters::testing {
namespace {

api::Entity monster_of(MonstersApp& app) {
    return app.entity("monster_den_1");
}

TEST(MonsterSpecial, APlayerInItsBandIsMarkedAndTheHitLandsOnTheMarkAtItsHitTime) {
    MonstersApp app = burrower_app(burrower());
    app.ticks();
    // 6 m away: inside the 3 to 10 m band.
    const api::Entity ada = app.player(506.0F);
    app.ticks();
    app.ok("assert.monster_mode den special");
    const api::Entity mole = monster_of(app);
    const MonsterMark mark = app.world().get<const MonsterMark>(mole);
    ASSERT_EQ(mark.spots.size(), 1U) << "one mark without spots";
    EXPECT_LT(distance_between(mark.spots[0], {506.0F, 0.0F, 0.0F}), 1e-4F) << "the player's feet";
    // The player steps 1 m aside: the mark stays where it was (locked at the start).
    place(app, ada, {506.0F, 0.9F, 1.0F});
    // Tick 84 (1.3 s rounded up): it turns intangible and is sent to the mark.
    app.ticks(83);
    EXPECT_FALSE(app.world().has<api::Intangible>(mole));
    EXPECT_FALSE(app.world().has<api::PhysicsTeleport>(mole));
    app.ticks();
    app.ok("assert.monster_intangible den yes");
    const api::PhysicsTeleport teleport = app.world().get<const api::PhysicsTeleport>(mole);
    const gameplay_api::CharacterSize size{};
    EXPECT_LT(distance_between(teleport.position, mark.spots[0] + Vec3{0.0F, size.height / 2.0F, 0.0F}), 1e-4F);
    EXPECT_EQ(app.world().get<const MonsterMark>(mole), mark) << "still locked";
    // The physics is the engine's: put the body where the teleport asked.
    app.world().remove<api::PhysicsTeleport>(mole);
    app.world().add<api::Transform>(mole, api::Transform{.translation = teleport.position});
    app.ok("assert.monster_relocated den 84");
    // Tick 116 (1.8 s): solid again before the hit.
    app.ticks(31);
    app.ok("assert.monster_intangible den yes");
    app.ticks();
    app.ok("assert.monster_intangible den no");
    // Tick 128 (2.0 s): the hit, not one tick before; the player 1 m from the mark is inside.
    app.ticks(11);
    EXPECT_TRUE(hits_of(app).empty());
    EXPECT_NE(app.error_of("assert.monster_release den 128"), "");
    app.ticks();
    ASSERT_EQ(hits_of(app).size(), 1U);
    EXPECT_EQ(hits_of(app)[0].first, ada);
    EXPECT_EQ(hits_of(app)[0].second, 14U);
    app.ok("assert.monster_release den 128");
    app.ok("assert.monster_bite den 128");
    app.ok("assert.monster_mode den special_recover");
    EXPECT_FALSE(app.world().has<MonsterMark>(mole)) << "the mark goes at the hit";
    const Monster& state = app.world().get<const Monster>(mole);
    EXPECT_EQ(state.specials, 1U);
    EXPECT_EQ(state.swings, 0U);
}

TEST(MonsterSpecial, APlayerWhoLeavesTheMarkedCircleIsSafe) {
    MonstersApp app = burrower_app(burrower());
    app.ticks();
    const api::Entity ada = app.player(506.0F);
    app.ticks();
    app.ok("assert.monster_mode den special");
    // 2.5 m from the mark: beyond its 1.8 m circle.
    place(app, ada, {506.0F, 0.9F, 2.5F});
    app.ticks(128);
    app.ok("assert.monster_release den 128");
    EXPECT_TRUE(hits_of(app).empty());
}

TEST(MonsterSpecial, ItRecoversThenSwipesInReachAndWaitsItsCooldownBeforeTheNextSpecial) {
    MonstersApp app = burrower_app(burrower());
    app.ticks();
    const api::Entity ada = app.player(506.0F);
    app.ticks();
    app.ticks(128);
    app.ok("assert.monster_mode den special_recover");
    // Recovery 1.2 s (77 ticks).
    app.ticks(76);
    app.ok("assert.monster_mode den special_recover");
    app.ticks();
    app.ok("assert.monster_mode den chase");
    // Still in the band but cooling down: it chases instead of burrowing again.
    place(app, ada, {506.0F, 0.9F, 0.0F});
    app.ticks(5);
    EXPECT_NE(app.error_of("assert.monster_mode den special"), "");
    // In reach of its swipe it swings as any monster.
    const Vec3 at = app.world().get<const api::Transform>(monster_of(app)).translation;
    place(app, ada, at + Vec3{1.0F, 0.0F, 0.0F});
    app.ticks();
    app.ok("assert.monster_mode den windup");
    // The cooldown (8 to 14 s from the hit) over, it burrows again from its band.
    place(app, ada, at + Vec3{6.0F, 0.0F, 0.0F});
    bool again = false;
    for (int tick = 0; tick < 14 * 64; ++tick) {
        app.ticks();
        if (app.error_of("assert.monster_mode den special").empty()) {
            again = true;
            break;
        }
    }
    EXPECT_TRUE(again) << "it burrows again once cooled down";
}

TEST(MonsterSpecial, ACommittedSwipeDoesNotTurnThroughItsWindUp) {
    MonsterKind swiper = rat_kind();
    swiper.attack.commit_aim = true;
    swiper.attack.windup_seconds = 0.8F;
    MonstersApp app = burrower_app(swiper);
    app.ticks();
    const api::Entity ada = app.player(501.0F);
    app.ticks();
    app.ok("assert.monster_mode den windup");
    const api::Entity mole = monster_of(app);
    const float yaw = app.world().get<const gameplay_api::LookAngles>(mole).yaw;
    place(app, ada, {500.0F, 0.9F, 1.0F});
    app.ticks(10);
    EXPECT_EQ(app.world().get<const gameplay_api::LookAngles>(mole).yaw, yaw);
}

// A Cave-In: from 3 to 10 m it marks up to two players and two extra spots on each one's line, 1.2 m circles 2 m apart;
// rocks fall from 1.3 s; the hit at 2.0 s.
MonsterKind caver() {
    MonsterKind kind = burrower();
    MonsterSpecial special = kind.specials[0];
    special.relocate = std::nullopt;
    special.radius = 1.2F;
    special.spots = MonsterSpecialSpots{.max_marked = 2, .extra_per_mark = 2, .spacing = 2.0F};
    special.telegraph.rockfall = MonsterRockfall{.from_seconds = 1.65F,
                                                 .height = 6.0F,
                                                 .rocks = 2,
                                                 .size = 0.9F,
                                                 .color = {0.4F, 0.35F, 0.3F},
                                                 .rest_seconds = 0.4F,
                                                 .dust_seconds = 0.5F,
                                                 .dust_color = {0.5F, 0.45F, 0.4F},
                                                 .dust_opacity = 0.6F};
    kind.specials = {special};
    return kind;
}

TEST(MonsterSpecial, ACaveInMarksThePlayersInRangeHitsEverySpotOnceAndASideStepDodgesIt) {
    MonstersApp app = burrower_app(caver());
    app.ticks();
    // Bea is nearest (5 m: the target), Ada 6 m, Cal 7 m (beyond the two marked).
    const api::Entity bea = named_player(app, "bea", {504.0F, 0.9F, 3.0F});
    const api::Entity ada = named_player(app, "ada", {506.0F, 0.9F, 0.0F});
    const api::Entity cal = named_player(app, "cal", {507.0F, 0.9F, 0.0F});
    app.ticks();
    app.ok("assert.monster_mode den special");
    const MonsterMark marks = app.world().get<const MonsterMark>(monster_of(app));
    ASSERT_EQ(marks.spots.size(), 2U) << "the two nearest";
    EXPECT_LT(distance_between(marks.spots[0], {504.0F, 0.0F, 3.0F}), 1e-4F) << "the target first";
    EXPECT_LT(distance_between(marks.spots[1], {506.0F, 0.0F, 0.0F}), 1e-4F);
    app.update();
    app.ok("assert.monster_marks den 6");
    app.ok("assert.monster_rocks den 0");
    // Bea steps 1.5 m to the side of her line (from the monster through her): out of all spots.
    const Vec3 side = Vec3{-0.6F, 0.0F, 0.8F} * 1.5F;
    place(app, bea, Vec3{504.0F, 0.9F, 3.0F} + side);
    app.ticks(127);
    EXPECT_TRUE(hits_of(app).empty()) << "not one tick before";
    app.ticks();
    app.ok("assert.monster_release den 128");
    app.update();
    app.ok("assert.monster_marks den 0");
    app.ok("assert.monster_mark den gone");
    // Ada stands on her mark; Cal on two overlapping spots (Ada's and its extra beyond): once.
    auto landed = hits_of(app);
    const auto by_entity = [](const auto& left, const auto& right) { return left.first.bits < right.first.bits; };
    std::ranges::sort(landed, by_entity);
    std::vector<std::pair<api::Entity, std::uint32_t>> expected{{ada, 14}, {cal, 14}};
    std::ranges::sort(expected, by_entity);
    EXPECT_EQ(landed, expected);
}

TEST(MonsterSpecial, InvalidSpecialDataIsReported) {
    MonsterKind bad = burrower();
    MonsterSpecial special = bad.specials[0];
    special.min_range = 1.0F;
    special.cooldown_seconds = {9.0F, 8.0F};
    special.relocate = MonsterRelocate{.move_at = 1.0F, .intangible_from = 1.3F, .intangible_until = 2.5F};
    bad.specials = {special};
    const std::string problems = problems_of(bad);
    for (const char* expected : {"special.min_range 1 is inside the basic attack's reach 1.5",
                                 "special.cooldown_seconds", "special.relocate needs"}) {
        EXPECT_NE(problems.find(expected), std::string::npos) << expected << ": " << problems;
    }
}

// A `rock` body stands in every ray that starts beyond x 507.5 (the extra spot beyond the mark at 508): a wall between
// that spot and anyone near it.
std::optional<api::CastHit> rock_beyond_ray(api::World& world, const api::RayCast& ray) {
    if (ray.origin.x < 507.5F) {
        return std::nullopt;
    }
    const auto rock = find(world, "rock");
    if (!rock) {
        return std::nullopt;
    }
    return api::CastHit{
        .entity = *rock, .name = "rock", .distance = 0.3F, .point = ray.origin, .normal = {1.0F, 0.0F, 0.0F}};
}

// Ada is marked at 506 (extras at 504 and 508); she steps to 507.6, out of her own circle (1.6 m) and inside the extra
// spot's at 508 (0.4 m). Without a wall it hits her; with a rock between that spot and her it does not (the area
// burst's wall rule).
std::size_t cave_in_on_an_extra_spot(bool wall) {
    MonstersApp app = burrower_app(caver());
    if (wall) {
        app.world().insert_resource(
            api::PhysicsCaster{.ray = &rock_beyond_ray, .shape = &glob_meets, .arc = &no_physics_arc});
        const auto rock = app.world().spawn_named("rock");
        EXPECT_TRUE(rock.has_value());
        app.world().add<api::Transform>(*rock, api::Transform{.translation = {508.0F, 0.9F, 0.0F}});
    }
    app.ticks();
    const api::Entity ada = named_player(app, "ada", {506.0F, 0.9F, 0.0F});
    app.ticks();
    app.ok("assert.monster_mode den special");
    app.update();
    app.ok("assert.monster_marks den 3");
    place(app, ada, {507.6F, 0.9F, 0.0F});
    app.ticks(128);
    app.ok("assert.monster_release den 128");
    for (const auto& [target, amount] : hits_of(app)) {
        EXPECT_EQ(target, ada);
    }
    return hits_of(app).size();
}

TEST(MonsterSpecial, ACaveInExtraSpotHitsAPlayerInItsCircleUnlessAWallStandsBetween) {
    EXPECT_EQ(cave_in_on_an_extra_spot(false), 1U) << "the extra spot hits";
    EXPECT_EQ(cave_in_on_an_extra_spot(true), 0U) << "the rock shields the player from that spot";
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
