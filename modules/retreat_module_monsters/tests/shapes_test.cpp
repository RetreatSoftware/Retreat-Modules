// The shapes of a special beyond circles on marks (the Crystal Behemoth): a frontal box, spots that hit one after
// another, a growing shockwave, and a kind with several specials. Replaces these Rust tests of
// tests/monsters/special_shapes.rs, one each:
// a_slam_hurts_who_stands_in_its_box_at_the_hit_and_a_step_out_of_it_dodges,
// a_box_lies_along_the_line_from_the_feet_through_its_spot,
// erupting_spots_hit_one_after_another_nearest_first_and_each_player_once,
// staggered_spots_are_ordered_nearest_the_monster_first,
// a_shockwave_hurts_when_its_front_passes_unless_jumped_or_behind_a_wall,
// a_shockwave_front_grows_from_the_hit_and_its_band_is_low_and_thin,
// erupting_crystals_rise_from_below_the_ground_then_stand_then_go,
// the_first_ready_special_whose_band_holds_the_target_is_picked,
// a_cooled_down_first_special_lets_the_second_run_on_every_machine, invalid_shapes_are_reported.
#include <algorithm>
#include <numbers>

#include "retreat_module_monsters/decide.hpp"
#include "retreat_module_monsters/special_effects.hpp"
#include "retreat_module_monsters/special_rules.hpp"
#include "specials.hpp"

namespace retreat::modules_monsters::testing {
namespace {

// The burrower's special without its move: 2 s to the hit, 1.2 s recovery, a 3 to 10 m band.
MonsterSpecial plain() {
    MonsterSpecial special = burrower().specials[0];
    special.relocate = std::nullopt;
    return special;
}

MonsterKind with_specials(std::vector<MonsterSpecial> specials) {
    MonsterKind kind = burrower();
    kind.specials = std::move(specials);
    return kind;
}

// A slam: one spot 2 m ahead, a 3 m by 3 m box round it (x 500.5 to 503.5, z -1.5 to 1.5).
MonsterSpecial slam() {
    MonsterSpecial special = plain();
    special.min_range = 2.0F;
    special.max_range = 4.0F;
    special.aim = MonsterSpecialAim::ahead(2.0F);
    special.area = MonsterSpecialArea::box(3.0F, 3.0F);
    return special;
}

// Ada at 503 (3 m ahead), Bea beside the box; Ada steps to `ada_then` before the hit.
std::size_t slam_hits(Vec3 ada_then) {
    MonstersApp app = burrower_app(with_specials({slam()}));
    app.ticks();
    const api::Entity ada = named_player(app, "ada", {503.0F, 0.9F, 0.0F});
    named_player(app, "bea", {503.0F, 0.9F, 1.8F});
    app.ticks();
    app.ok("assert.monster_mode den special");
    app.update();
    // The box's fill counts as its one area.
    app.ok("assert.monster_marks den 1");
    place(app, ada, ada_then);
    app.ticks(127);
    EXPECT_TRUE(hits_of(app).empty()) << "not one tick before the hit";
    app.ticks();
    app.ok("assert.monster_releases den 128");
    return hits_of(app).size();
}

TEST(MonsterShapes, ASlamHurtsWhoStandsInItsBoxAtTheHitAndAStepOutOfItDodges) {
    EXPECT_EQ(slam_hits({503.0F, 0.9F, 0.0F}), 1U) << "Ada only, Bea is beside the box";
    EXPECT_EQ(slam_hits({503.0F, 0.9F, 1.7F}), 0U);
}

TEST(MonsterShapes, ABoxLiesAlongTheLineFromTheFeetThroughItsSpot) {
    const Vec3 feet{};
    const Vec3 spot{2.0F, 0.0F, 0.0F};
    EXPECT_TRUE(in_special_box(feet, spot, 3.0F, 2.0F, {3.4F, 0.0F, 0.9F}));
    EXPECT_FALSE(in_special_box(feet, spot, 3.0F, 2.0F, {3.6F, 0.0F, 0.0F}));
    EXPECT_FALSE(in_special_box(feet, spot, 3.0F, 2.0F, {2.0F, 0.0F, 1.1F}));
    EXPECT_NEAR(special_box_yaw(feet, spot), std::numbers::pi_v<float> / 2.0F, 1e-5F);
}

// An eruption: Ada's feet marked and two extras on her line (504, 506, 508), 0.9 m circles, each spot 0.25 s (16 ticks)
// after the one nearer the monster.
MonsterSpecial eruption() {
    MonsterSpecial special = plain();
    special.radius = 0.9F;
    special.spots = MonsterSpecialSpots{.max_marked = 1, .extra_per_mark = 2, .spacing = 2.0F};
    special.stagger_seconds = 0.25F;
    return special;
}

TEST(MonsterShapes, ErruptingSpotsHitOneAfterAnotherNearestFirstAndEachPlayerOnce) {
    MonstersApp app = burrower_app(with_specials({eruption()}));
    app.ticks();
    const api::Entity ada = named_player(app, "ada", {506.0F, 0.9F, 0.0F});
    app.ticks();
    app.update();
    app.ok("assert.monster_marks den 3");
    app.ticks(128);
    app.ok("assert.monster_releases den 128");
    EXPECT_TRUE(hits_of(app).empty()) << "the first spot (504) misses Ada";
    app.ticks(16);
    ASSERT_EQ(hits_of(app).size(), 1U) << "her own spot at tick 144";
    EXPECT_EQ(hits_of(app)[0].first, ada);
    EXPECT_EQ(hits_of(app)[0].second, 14U);
    // She steps onto the last spot (508): already hurt by this special, not again.
    place(app, ada, {508.0F, 0.9F, 0.0F});
    app.ticks(16);
    app.ok("assert.monster_releases den 128 144 160");
    EXPECT_EQ(hits_of(app).size(), 1U);
}

TEST(MonsterShapes, StaggeredSpotsAreOrderedNearestTheMonsterFirst) {
    const MonsterSpecial special = eruption();
    const std::vector<Vec3> spots = spots_in_order(special, {}, {{6.0F, 0.0F, 0.0F}});
    ASSERT_EQ(spots.size(), 3U);
    EXPECT_EQ(std::round(spots[0].x), 4.0F);
    EXPECT_EQ(std::round(spots[1].x), 6.0F);
    EXPECT_EQ(std::round(spots[2].x), 8.0F);
    EXPECT_NEAR(spot_hit_seconds(special, 2), 2.5F, 1e-6F);
    EXPECT_NEAR(special.last_hit_seconds(), 2.5F, 1e-6F);
}

MonsterShockwave wave() {
    return MonsterShockwave{
        .speed = 7.0F, .width = 0.6F, .clear_height = 0.35F, .color = {0.4F, 0.9F, 1.0F}, .opacity = 0.7F};
}

// Resonance: a ring from its own feet at the hit, 7 m/s out to 7 m.
MonsterSpecial resonance() {
    MonsterSpecial special = plain();
    special.min_range = 2.0F;
    special.max_range = 7.0F;
    special.radius = 7.0F;
    special.aim = MonsterSpecialAim::itself();
    special.area = MonsterSpecialArea::shockwave(wave());
    return special;
}

// Every ray meets the `rock` when there is one (a wall round the monster).
std::optional<api::CastHit> rock_ray(api::World& world, const api::RayCast& ray) {
    const auto rock = find(world, "rock");
    if (!rock) {
        return std::nullopt;
    }
    return api::CastHit{
        .entity = *rock, .name = "rock", .distance = 0.3F, .point = ray.origin, .normal = {1.0F, 0.0F, 0.0F}};
}

// Ada 5 m away: the front reaches her 0.71 s (46 ticks) after the hit at 128. `jump` lifts her feet 0.5 m from tick 165
// to 185; `wall` puts a rock between.
std::size_t resonance_hits(bool jump, bool wall) {
    MonstersApp app = burrower_app(with_specials({resonance()}));
    if (wall) {
        app.world().insert_resource(api::PhysicsCaster{.ray = &rock_ray, .shape = &glob_meets, .arc = &no_physics_arc});
        const auto rock = app.world().spawn_named("rock");
        EXPECT_TRUE(rock.has_value());
        app.world().add<api::Transform>(*rock, api::Transform{.translation = {502.5F, 0.9F, 0.0F}});
    }
    app.ticks();
    const api::Entity ada = named_player(app, "ada", {505.0F, 0.9F, 0.0F});
    app.ticks();
    app.ticks(128);
    app.ok("assert.monster_releases den 128");
    app.ticks(36);
    if (jump) {
        place(app, ada, {505.0F, 1.4F, 0.0F});
    }
    app.ticks(9);
    EXPECT_TRUE(hits_of(app).empty()) << "the front is not at 5 m before tick 174";
    app.ticks(20);
    if (!jump && !wall) {
        app.ok("assert.monster_releases den 128 174");
    }
    return hits_of(app).size();
}

TEST(MonsterShapes, AShockwaveHurtsWhenItsFrontPassesUnlessJumpedOrBehindAWall) {
    EXPECT_EQ(resonance_hits(false, false), 1U);
    EXPECT_EQ(resonance_hits(true, false), 0U) << "jumped over it";
    EXPECT_EQ(resonance_hits(false, true), 0U) << "the rock shields";
}

TEST(MonsterShapes, AShockwaveFrontGrowsFromTheHitAndItsBandIsLowAndThin) {
    const MonsterShockwave shock = wave();
    EXPECT_FALSE(shockwave_front(shock, 7.0F, -0.01F).has_value());
    ASSERT_TRUE(shockwave_front(shock, 7.0F, 0.5F).has_value());
    EXPECT_NEAR(*shockwave_front(shock, 7.0F, 0.5F), 3.5F, 1e-5F);
    EXPECT_FALSE(shockwave_front(shock, 7.0F, 1.01F).has_value());
    const Vec3 centre{};
    EXPECT_TRUE(shockwave_reaches(shock, centre, 3.5F, {3.2F, 0.0F, 0.0F}));
    EXPECT_FALSE(shockwave_reaches(shock, centre, 3.5F, {2.8F, 0.0F, 0.0F}));
    EXPECT_FALSE(shockwave_reaches(shock, centre, 3.5F, {3.6F, 0.0F, 0.0F}));
    EXPECT_FALSE(shockwave_reaches(shock, centre, 3.5F, {3.2F, 0.4F, 0.0F}));
}

TEST(MonsterShapes, ErupingCrystalsRiseFromBelowTheGroundThenStandThenGo) {
    const MonsterCrystals crystals{.count = 4,
                                   .height = 1.6F,
                                   .width = 0.4F,
                                   .rise_seconds = 0.25F,
                                   .rest_seconds = 0.8F,
                                   .color = {0.4F, 0.9F, 1.0F},
                                   .glow = 2.0F};
    EXPECT_TRUE(rising_crystals(crystals, 0.9F, -0.01F).empty());
    // The middle shard's tip: half its height up its own (slightly leaning) axis.
    const auto top = [](const std::vector<RockPiece>& pieces) {
        return (pieces[0].offset +
                coresdk_math::rotate(pieces[0].rotation, Vec3{0.0F, 1.0F, 0.0F}) * (pieces[0].size.y / 2.0F))
            .y;
    };
    const auto early = rising_crystals(crystals, 0.9F, 0.02F);
    const auto risen = rising_crystals(crystals, 0.9F, 0.25F);
    ASSERT_EQ(risen.size(), 4U);
    EXPECT_LT(top(early), top(risen));
    EXPECT_GE(top(risen), 1.55F) << "the tallest shard's tip near the full height";
    EXPECT_LE(top(risen), 1.6F) << "never above it";
    EXPECT_EQ(rising_crystals(crystals, 0.9F, 1.05F).size(), 0U);
}

TEST(MonsterShapes, TheFirstReadySpecialWhoseBandHoldsTheTargetIsPicked) {
    const std::vector<MonsterSpecial> specials{eruption(), resonance()};
    const auto picked = [&](const std::vector<std::uint32_t>& cooldowns, std::uint32_t gap, float distance) {
        return pick_special(specials, cooldowns, gap, distance);
    };
    // At 5 m both bands hold the target: the first in the list.
    EXPECT_EQ(picked({}, 0, 5.0F), std::optional<std::size_t>(0));
    // The first cooling down: the second.
    EXPECT_EQ(picked({90, 0}, 0, 5.0F), std::optional<std::size_t>(1));
    // Within the gap after the last special: none.
    EXPECT_EQ(picked({}, 30, 5.0F), std::nullopt);
    // Only the eruption's band reaches 9 m.
    EXPECT_EQ(picked({}, 0, 9.0F), std::optional<std::size_t>(0));
    EXPECT_EQ(picked({0, 0}, 0, 1.0F), std::nullopt);
}

TEST(MonsterShapes, ACooledDownFirstSpecialLetsTheSecondRunOnEveryMachine) {
    MonstersApp app = burrower_app(with_specials({eruption(), resonance()}));
    app.ticks();
    app.ok("monsters.special_cooldown den 0 30");
    EXPECT_NE(app.error_of("monsters.special_cooldown den 2 1"), "");
    named_player(app, "ada", {505.0F, 0.9F, 0.0F});
    app.ticks();
    app.ok("assert.monster_mode den special");
    app.ok("assert.monster_special den 1");
}

TEST(MonsterShapes, InvalidShapesAreReported) {
    MonsterSpecial box_on_feet = slam();
    box_on_feet.aim = MonsterSpecialAim::feet();
    MonsterSpecial wide_rim = slam();
    wide_rim.telegraph.rim = 5.0F;
    MonsterSpecial late = eruption();
    late.stagger_seconds = 1.0F;
    for (const auto& [bad, words] : std::vector<std::pair<MonsterSpecial, const char*>>{
             {box_on_feet, "Box"}, {wide_rim, "rim"}, {late, "recover"}}) {
        const std::string problems = problems_of(with_specials({bad}));
        EXPECT_NE(problems.find(words), std::string::npos) << words << " in: " << problems;
    }
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
