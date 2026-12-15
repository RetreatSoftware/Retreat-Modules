// Noticing, the bite's timing, the death clip's wait, committed strikes and sweeps, and bad data. Replaces these Rust
// tests of tests/monsters/main.rs, one each: from_rest_it_notices_for_its_notice_time_then_chases_and_walks_home,
// the_bite_lands_at_the_end_of_the_windup_not_one_tick_before, a_dead_monster_stays_for_its_death_clip_then_goes,
// a_kind_with_its_own_size_gets_a_body_of_that_size_standing_on_its_spot, invalid_model_data_is_reported,
// a_committed_strike_sweeps_to_its_spot_and_a_side_step_leaves_it, invalid_strike_data_is_reported,
// a_striker_keeps_the_aim_it_wound_up_with_while_the_player_steps_aside,
// a_sweep_crosses_its_own_arc_out_to_the_tip_and_commits_its_aim.
// (the_animation_commands_pose_freeze_and_assert_clips and a_monster_that_loses_health_flashes... are in
// animate_test.cpp.)
#include <algorithm>
#include <cmath>
#include <numbers>

#include "harness.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_module_monsters/decide.hpp"

namespace retreat::modules_monsters::testing {
namespace {

using gameplay_api::Health;

MonstersApp rat_app() {
    return MonstersApp({giant_rat()}, true);
}

[[nodiscard]] Vec3 velocity_of(MonstersApp& app, api::Entity entity) {
    const auto* velocity = app.world().try_get<const api::PhysicsVelocitySet>(entity);
    return velocity == nullptr ? Vec3{} : velocity->value;
}

[[nodiscard]] float vec_length(const Vec3& vector) {
    return std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
}

TEST(MonstersBehaviour, AKindWithItsOwnSizeGetsABodyOfThatSizeStandingOnItsSpot) {
    MonstersApp app = rat_app();
    app.ticks();
    const api::Entity rat = app.entity("monster_den_1");
    EXPECT_NEAR(app.world().get<const api::Transform>(rat).translation.y, 0.3255F, 1e-4F) << "middle of a 0.651 m body";
    const gameplay_api::CharacterSize size{.radius = 0.32F, .height = 0.651F, .eye_height = 0.45F};
    const auto& body = app.world().get<const api::PhysicsBody>(rat);
    EXPECT_EQ(body.kind, api::PhysicsBodyKind::Character);
    EXPECT_EQ(body.shape.type, api::PhysicsShapeType::Capsule);
    EXPECT_FLOAT_EQ(body.shape.half_height, size.capsule_half_height());
    EXPECT_FLOAT_EQ(body.shape.radius, 0.32F);
}

TEST(MonstersBehaviour, FromRestItNoticesForItsNoticeTimeThenChasesAndWalksHome) {
    MonstersApp app = rat_app();
    app.ticks();
    const api::Entity ada = app.player(505.0F);
    app.ticks();
    app.ok("assert.monster_mode den notice");
    const api::Entity rat = app.entity("monster_den_1");
    EXPECT_EQ(velocity_of(app, rat), Vec3{}) << "stands while noticing";
    // 0.6 s = 39 ticks of noticing (38.4 rounded up).
    app.ticks(38);
    app.ok("assert.monster_mode den notice");
    app.ticks();
    app.ok("assert.monster_mode den chase");
    // Beyond its leash (the body does not move here: put it there) it walks home.
    app.world().add<api::Transform>(rat, api::Transform{.translation = {516.0F, 0.33F, 0.0F}});
    app.move_to(ada, 520.0F);
    app.ticks();
    app.ok("assert.monster_mode den return");
    EXPECT_NEAR(vec_length(velocity_of(app, rat)), 1.5F, 1e-4F) << "walks home at its return speed";
}

TEST(MonstersBehaviour, TheBiteLandsAtTheEndOfTheWindupNotOneTickBefore) {
    MonstersApp app = rat_app();
    app.ticks();
    const api::Entity ada = app.player(501.0F);
    app.ticks(40);
    app.ok("assert.monster_mode den chase");
    app.ticks();
    app.ok("assert.monster_mode den windup");
    // 0.5 s = 32 ticks: nothing after 31, the bite at 32.
    app.ticks(31);
    EXPECT_TRUE(app.world().resource<Seen>().hits.empty());
    EXPECT_NE(app.error_of("assert.monster_bite den 32"), "");
    app.ticks();
    const auto& hits = app.world().resource<Seen>().hits;
    ASSERT_EQ(hits.size(), 1U);
    EXPECT_EQ(hits[0].first, ada);
    EXPECT_EQ(hits[0].second, 6U);
    app.ok("assert.monster_bite den 32");
    EXPECT_NE(app.error_of("assert.monster_bite den 31"), "");
    app.ok("assert.monster_mode den recover");
}

TEST(MonstersBehaviour, ADeadMonsterStaysForItsDeathClipThenGoes) {
    MonstersApp app = rat_app();
    app.ticks();
    const api::Entity rat = app.entity("monster_den_1");
    Health health = Health::full(20);
    health.apply_damage(20);
    app.world().add<Health>(rat, health);
    gameplay_api::write_message(app.world(),
                                gameplay_api::CombatantDied{.victim = rat,
                                                            .faction = gameplay_api::CombatFaction::monster(),
                                                            .killer = std::nullopt,
                                                            .position = {500.0F, 0.33F, 0.0F}});
    app.ticks();
    app.ok("assert.monster_dead den");
    app.ok("assert.monsters_seen 0");
    EXPECT_TRUE(app.world().has<api::Intangible>(rat));
    EXPECT_FALSE(app.world().has<api::RemovePhysicsBody>(rat)) << "stays for 1.2 s";
    // 1.2 s = 77 ticks.
    app.ticks(76);
    EXPECT_FALSE(app.world().has<api::RemovePhysicsBody>(rat));
    app.ticks();
    EXPECT_TRUE(app.world().has<api::RemovePhysicsBody>(rat));
}

bool contains_all(const std::string& text, std::initializer_list<const char*> parts) {
    return std::ranges::all_of(parts, [&](const char* part) {
        const bool found = text.find(part) != std::string::npos;
        EXPECT_TRUE(found) << part << ": " << text;
        return found;
    });
}

std::string joined_problems(MonsterKind kind) {
    MonstersConfig config;
    config.kinds = {std::move(kind)};
    std::string text;
    for (const std::string& problem : config.problems()) {
        text += problem + "\n";
    }
    return text;
}

TEST(MonstersBehaviour, InvalidModelDataIsReported) {
    MonsterKind bad = giant_rat();
    if (!bad.model.has_value() || !bad.model->clips.attack.has_value() || !bad.model->clips.hit.has_value()) {
        FAIL() << "giant_rat() must have a model with attack and hit clips";
    }
    bad.model->clips.attack->hit_seconds = 2.0F;
    bad.model->clips.hit->moving_mask = "tail";
    contains_all(joined_problems(bad), {"hit time 2", "hit mask `tail`"});
}

// The Hollow Miner's Pickaxe Swing in little: the tip lands 1.24 m ahead, a little to its right.
MonsterKind striker() {
    MonsterKind kind = rat_kind();
    kind.id = "striker";
    kind.attack.reach = 1.24F;
    kind.attack.arc_degrees = 0.0F;
    kind.attack.windup_seconds = 1.1F;
    kind.attack.recover_seconds = 0.8F;
    kind.strike = MonsterStrike{.forward = 1.24F, .side = -0.16F, .radius = 0.45F};
    return kind;
}

// How far `point` is from the swept segment of a swing from the origin (horizontal).
float distance_from_sweep(const SwingShape& shape, const Vec3& point) {
    const float along = std::clamp(point.x * shape.forward.x + point.y * shape.forward.y + point.z * shape.forward.z,
                                   0.0F, shape.reach);
    const float dx = shape.forward.x * along - point.x;
    const float dz = shape.forward.z * along - point.z;
    return std::sqrt(dx * dx + dz * dz);
}

TEST(MonstersBehaviour, ACommittedStrikeSweepsToItsSpotAndASideStepLeavesIt) {
    const MonsterKind miner = striker();
    if (!miner.strike.has_value()) {
        FAIL() << "striker() must have a strike";
    }
    EXPECT_TRUE(miner.strike->problems("striker").empty());
    // Facing -Z (yaw 0): forward -Z, left -X.
    const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(0.0F);
    const Vec3 left = axes.right * -1.0F;
    const SwingShape shape = swing_shape(miner, axes.forward, left);
    EXPECT_EQ(shape.rays, 1U);
    EXPECT_EQ(shape.arc_degrees, 0.0F);
    const Vec3 spot{0.16F, 0.0F, -1.24F};
    EXPECT_NEAR(shape.reach, vec_length(spot), 1e-4F);
    const Vec3 want = spot * (1.0F / vec_length(spot));
    EXPECT_LT(vec_length(shape.forward - want), 1e-4F);
    const float hit_reach = shape.radius + 0.35F;
    // A player standing where the miner aimed is hit.
    EXPECT_LT(distance_from_sweep(shape, {0.0F, 0.0F, -1.1F}), hit_reach);
    // One metre aside (what a side-step in the 1.1 s telegraph covers easily) it is not.
    for (const float aside : {-1.0F, 1.0F}) {
        EXPECT_GT(distance_from_sweep(shape, {aside, 0.0F, -1.1F}), hit_reach) << aside;
    }
    // A plain melee kind keeps its arc swing.
    const SwingShape arc = swing_shape(rat_kind(), axes.forward, left);
    EXPECT_EQ(arc.arc_degrees, 90.0F);
    EXPECT_FLOAT_EQ(arc.reach, 1.8F);
    EXPECT_FLOAT_EQ(arc.radius, 0.3F);
}

TEST(MonstersBehaviour, InvalidStrikeDataIsReported) {
    MonsterKind bad = striker();
    bad.strike = MonsterStrike{.forward = 0.0F, .side = std::nanf(""), .radius = -1.0F};
    bad.ranged = spitter_kind().ranged;
    contains_all(joined_problems(bad),
                 {"strike.forward", "strike.radius", "strike.side", "both `ranged` and `strike`"});
}

TEST(MonstersBehaviour, AStrikerKeepsTheAimItWoundUpWithWhileThePlayerStepsAside) {
    MonsterKind miner = striker();
    miner.id = "rat";
    MonstersApp app({miner});
    app.ticks();
    const api::Entity ada = app.player(501.0F);
    app.ticks();
    app.ok("assert.monster_mode den windup");
    const api::Entity monster = app.entity("monster_den_1");
    const float aimed = app.world().get<const gameplay_api::LookAngles>(monster).yaw;
    // The player steps aside: the striker does not turn after it.
    app.world().add<api::Transform>(ada, api::Transform{.translation = {501.0F, 0.9F, 2.0F}});
    app.ticks(60);
    app.ok("assert.monster_mode den windup");
    EXPECT_EQ(app.world().get<const gameplay_api::LookAngles>(monster).yaw, aimed);
    // 1.1 s is 71 ticks at 64 Hz: the hit lands in the wind-up's last tick, still on that aim.
    app.ticks(11);
    app.ok("assert.monster_mode den recover");
    EXPECT_EQ(app.world().get<const gameplay_api::LookAngles>(monster).yaw, aimed);
}

TEST(MonstersBehaviour, ASweepCrossesItsOwnArcOutToTheTipAndCommitsItsAim) {
    MonsterKind cleaver = rat_kind();
    cleaver.sweep = MonsterSweep{.from_degrees = 115.0F, .to_degrees = -31.0F, .reach = 1.25F};
    cleaver.attack.reach = 1.2F;
    // Facing -Z, its left is -X.
    const SwingShape shape = swing_shape(cleaver, {0.0F, 0.0F, -1.0F}, {-1.0F, 0.0F, 0.0F});
    EXPECT_NEAR(shape.arc_degrees, 146.0F, 1e-4F);
    // The arc's middle is 42 degrees to its left.
    const float middle = 42.0F * std::numbers::pi_v<float> / 180.0F;
    const Vec3 want{-std::sin(middle), 0.0F, -std::cos(middle)};
    EXPECT_LT(vec_length(shape.forward - want), 1e-5F);
    EXPECT_NEAR(shape.reach + shape.radius, 1.25F, 1e-5F) << "the ball's edge at the tip";
    EXPECT_GE(shape.rays, 13U) << "a ball every 12 degrees or less";
    MonstersConfig config;
    config.kinds = {cleaver};
    EXPECT_TRUE(config.problems().empty());
    // It commits its aim like a strike: it does not turn through the wind-up.
    MonstersApp app({cleaver});
    app.ticks();
    const api::Entity ada = app.player(501.0F);
    app.ticks();
    app.ok("assert.monster_mode den windup");
    const api::Entity rat = app.entity("monster_den_1");
    const float yaw = app.world().get<const gameplay_api::LookAngles>(rat).yaw;
    app.world().add<api::Transform>(ada, api::Transform{.translation = {500.0F, 0.9F, 1.0F}});
    app.ticks(10);
    EXPECT_EQ(app.world().get<const gameplay_api::LookAngles>(rat).yaw, yaw);
    // Bad data is named.
    MonsterKind bad = cleaver;
    bad.attack.reach = 2.0F;
    bad.sweep = MonsterSweep{.from_degrees = -10.0F, .to_degrees = 20.0F, .reach = 1.25F};
    contains_all(joined_problems(bad), {"sweep needs from_degrees above", "beyond sweep.reach"});
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
