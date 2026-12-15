// An area kind (the Crystal Crawler's Crystal Burst in little): the burst lands at the end of its wind-up on everyone
// inside its circle, not on a player who stepped out or stands behind a wall, then cools down. Replaces these Rust
// tests of tests/monsters/burst.rs, one each: the_burst_hurts_everyone_inside_at_the_wind_ups_last_tick_not_one_before,
// a_player_who_leaves_the_circle_during_the_wind_up_is_safe,
// a_wall_between_the_monster_and_a_player_inside_the_circle_shields_it,
// after_a_burst_it_stands_through_its_cooldown_then_bursts_again, invalid_area_data_is_reported.
// (The telegraph, fragments and glow tests are in marks_test.cpp.)
#include "harness.hpp"

namespace retreat::modules_monsters::testing {
namespace {

// A burster: winds up 1.4 s (90 ticks) when a player is within 2 m, bursts 2.5 m around its feet, then waits 3 s.
MonsterKind burster() {
    MonsterKind kind = rat_kind();
    kind.attack = MonsterAttack{.damage = 9,
                                .reach = 2.0F,
                                .arc_degrees = 0.0F,
                                .windup_seconds = 1.4F,
                                .recover_seconds = 0.9F,
                                .commit_aim = false};
    kind.area = MonsterArea{.radius = 2.5F,
                            .cooldown_seconds = 3.0F,
                            .telegraph = MonsterTelegraph{.color = {0.5F, 0.8F, 1.0F}, .opacity = 0.25F, .rim = 0.12F},
                            .fragments = MonsterFragments{.from_forward = -0.135F,
                                                          .from_side = 0.0F,
                                                          .from_height = 0.61F,
                                                          .count = 8,
                                                          .speed = 6.0F,
                                                          .pitch_degrees = 15.0F,
                                                          .radius = 0.06F,
                                                          .flight = 2.5F,
                                                          .color = {0.6F, 0.85F, 1.0F},
                                                          .glow = 3.0F}};
    return kind;
}

// Until the monster is winding up (the tick it began).
void until_windup(MonstersApp& app) {
    for (int tick = 0; tick < 200; ++tick) {
        app.ticks();
        if (app.error_of("assert.monster_mode den windup").empty()) {
            return;
        }
    }
    FAIL() << "it never wound up";
}

const std::vector<std::pair<api::Entity, std::uint32_t>>& hits(MonstersApp& app) {
    return app.world().resource<Seen>().hits;
}

TEST(MonsterBurst, HurtsEveryoneInsideAtTheWindUpsLastTickNotOneBefore) {
    MonstersApp app({burster()}, true);
    app.ticks();
    const api::Entity ada = app.player(501.5F);
    until_windup(app);
    // The tick the wind-up began counts as its first: 89 more ticks without a hit, the 90th hits.
    app.ticks(89);
    EXPECT_TRUE(hits(app).empty());
    EXPECT_NE(app.error_of("assert.monster_release den 90"), "");
    app.ticks();
    ASSERT_EQ(hits(app).size(), 1U);
    EXPECT_EQ(hits(app)[0].first, ada);
    EXPECT_EQ(hits(app)[0].second, 9U);
    app.ok("assert.monster_release den 90");
    app.ok("assert.monster_bite den 90");
    app.ok("assert.monster_mode den recover");
}

TEST(MonsterBurst, APlayerWhoLeavesTheCircleDuringTheWindUpIsSafe) {
    MonstersApp app({burster()}, true);
    app.ticks();
    const api::Entity ada = app.player(501.5F);
    until_windup(app);
    // Out to 2.6 m: just beyond the 2.5 m circle.
    app.move_to(ada, 502.6F);
    app.ticks(90);
    app.ok("assert.monster_release den 90");
    EXPECT_TRUE(hits(app).empty());
}

// A `pillar` body stands in every ray (a wall between the monster and the player).
std::optional<api::CastHit> pillar_ray(api::World& world, const api::RayCast&) {
    const auto pillar = find(world, "pillar");
    if (!pillar) {
        return std::nullopt;
    }
    return api::CastHit{
        .entity = *pillar, .name = "pillar", .distance = 0.4F, .point = {}, .normal = {1.0F, 0.0F, 0.0F}};
}

TEST(MonsterBurst, AWallBetweenTheMonsterAndAPlayerInsideTheCircleShieldsIt) {
    MonstersApp app({burster()}, true);
    app.world().insert_resource(api::PhysicsCaster{.ray = &pillar_ray, .shape = &glob_meets, .arc = &no_physics_arc});
    app.ticks();
    app.player(501.5F);
    const auto pillar = app.world().spawn_named("pillar");
    ASSERT_TRUE(pillar.has_value());
    app.world().add<api::Transform>(*pillar, api::Transform{.translation = {500.8F, 0.9F, 0.0F}});
    until_windup(app);
    app.ticks(90);
    app.ok("assert.monster_release den 90");
    EXPECT_TRUE(hits(app).empty());
}

TEST(MonsterBurst, AfterABurstItStandsThroughItsCooldownThenBurstsAgain) {
    MonstersApp app({burster()}, true);
    app.ticks();
    app.player(501.5F);
    until_windup(app);
    app.ticks(90);
    // Recovery 0.9 s (58 ticks), then it stands facing the player: the cooldown is 3 s (192 ticks) from the burst.
    app.ticks(100);
    app.ok("assert.monster_mode den chase");
    app.ticks(80);
    app.ok("assert.monster_mode den chase");
    app.ticks(20);
    app.ok("assert.monster_mode den windup");
}

TEST(MonsterBurst, InvalidAreaDataIsReported) {
    MonsterKind bad = burster();
    if (!bad.area.has_value()) {
        FAIL() << "burster() must have an area";
    }
    bad.area->radius = 1.5F;
    bad.area->fragments.count = 0;
    bad.area->telegraph.opacity = 2.0F;
    bad.strike = MonsterStrike{.forward = 1.0F, .side = 0.0F, .radius = 0.4F};
    MonstersConfig config;
    config.kinds = {bad};
    std::string problems;
    for (const std::string& problem : config.problems()) {
        problems += problem + "\n";
    }
    for (const char* expected : {"attack.reach 2 is beyond area.radius 1.5", "fragments.count", "telegraph.opacity",
                                 "`area` with `ranged` or `strike`"}) {
        EXPECT_NE(problems.find(expected), std::string::npos) << expected << ": " << problems;
    }
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
