// The pure rules of the behaviour, the burst, the shots and the specials. Replaces the unit tests of the Rust files:
// brain.rs: it_chases_winds_up_swings_and_recovers, from_rest_it_notices_first_then_chases,
//   the_swing_lands_exactly_windup_ticks_after_the_windup_began,
//   a_ranged_monster_spits_from_its_reach_and_backs_away_when_the_player_closes_in,
//   a_ranged_windup_commits_its_aim_while_a_melee_one_keeps_tracking,
//   a_committed_melee_strike_does_not_turn_through_its_windup_nor_at_the_hit,
//   beyond_its_leash_it_returns_home_and_heals_there,
//   an_area_kind_cooling_down_stands_facing_a_player_in_reach_then_winds_up;
// burst.rs: the_circle_counts_on_the_ground_plane_from_the_feet,
// fragments_leave_the_socket_in_an_even_ring_outward_and_up; fighting.rs: resting_and_walking_home_are_not_fighting;
// shots.rs: the_glob_leaves_the_muzzle_in_front_of_the_monster_along_its_aim,
// a_sideways_socket_and_a_pitch_turn_the_launch; special.rs:
// the_cooldown_lies_between_its_two_numbers_and_varies_by_use, the_target_and_the_nearest_players_in_range_are_marked,
//   extra_spots_lie_on_the_line_through_each_mark_beyond_and_before_it,
//   every_marked_player_can_step_out_of_every_spot_within_a_few_steps.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "retreat_module_monsters/burst.hpp"
#include "retreat_module_monsters/decide.hpp"
#include "retreat_module_monsters/fighting.hpp"
#include "retreat_module_monsters/shots.hpp"
#include "retreat_module_monsters/special_rules.hpp"
#include "specials.hpp"

namespace retreat::modules_monsters::testing {
namespace {

float len(const Vec3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

Senses senses_of(Mode mode, std::optional<Vec3> target) {
    Senses senses;
    senses.mode = mode;
    senses.target = target;
    senses.reach = 1.5F;
    senses.leash = 10.0F;
    senses.windup_ticks = 20;
    senses.recover_ticks = 30;
    return senses;
}

TEST(MonsterBrain, ItChasesWindsUpSwingsAndRecovers) {
    const Vec3 far{5.0F, 0.0F, 0.0F};
    const Vec3 near{1.0F, 0.0F, 0.0F};
    EXPECT_EQ(decide(senses_of(Mode::Idle, std::nullopt)).mode, Mode::Idle);
    const Decision chase = decide(senses_of(Mode::Idle, far));
    EXPECT_EQ(chase.mode, Mode::Chase);
    EXPECT_EQ(chase.walk_to, std::optional<Vec3>(far));
    const Decision windup = decide(senses_of(Mode::Chase, near));
    EXPECT_EQ(windup.mode, Mode::Windup);
    EXPECT_EQ(windup.timer, 20U);
    EXPECT_FALSE(windup.walk_to.has_value());
    Senses late = senses_of(Mode::Windup, near);
    late.timer = 1;
    const Decision swing = decide(late);
    EXPECT_TRUE(swing.swing);
    EXPECT_EQ(swing.mode, Mode::Recover);
    EXPECT_EQ(swing.timer, 30U);
    Senses done = senses_of(Mode::Recover, near);
    done.timer = 1;
    EXPECT_EQ(decide(done).mode, Mode::Chase);
}

TEST(MonsterBrain, FromRestItNoticesFirstThenChases) {
    const Vec3 far{5.0F, 0.0F, 0.0F};
    Senses first = senses_of(Mode::Idle, far);
    first.notice_ticks = 38;
    const Decision notice = decide(first);
    EXPECT_EQ(notice.mode, Mode::Notice);
    EXPECT_EQ(notice.timer, 38U);
    EXPECT_FALSE(notice.walk_to.has_value());
    EXPECT_EQ(notice.face, std::optional<Vec3>(far));
    Senses noticing = senses_of(Mode::Notice, far);
    noticing.timer = 2;
    EXPECT_EQ(decide(noticing).mode, Mode::Notice);
    noticing.timer = 1;
    EXPECT_EQ(decide(noticing).mode, Mode::Chase);
    // The player left while it noticed: back to rest.
    EXPECT_EQ(decide(senses_of(Mode::Notice, std::nullopt)).mode, Mode::Idle);
    // A chase already going does not notice again.
    Senses chasing = senses_of(Mode::Chase, far);
    chasing.notice_ticks = 38;
    EXPECT_EQ(decide(chasing).mode, Mode::Chase);
}

TEST(MonsterBrain, TheSwingLandsExactlyWindupTicksAfterTheWindupBegan) {
    Senses state = senses_of(Mode::Chase, Vec3{1.0F, 0.0F, 0.0F});
    state.windup_ticks = 32;
    std::uint32_t ticks_in_windup = 0;
    for (int guard = 0; guard < 1000; ++guard) {
        const Decision decision = decide(state);
        if (state.mode == Mode::Windup) {
            ++ticks_in_windup;
        }
        if (decision.swing) {
            break;
        }
        state.mode = decision.mode;
        state.timer = decision.timer;
    }
    EXPECT_EQ(ticks_in_windup, 32U);
}

Senses ranged_senses(Mode mode, std::optional<Vec3> target, float keep) {
    Senses senses = senses_of(mode, target);
    senses.reach = 11.0F;
    senses.keep_distance = keep;
    senses.commit_aim = true;
    return senses;
}

TEST(MonsterBrain, ARangedMonsterSpitsFromItsReachAndBacksAwayWhenThePlayerClosesIn) {
    const Vec3 far{20.0F, 0.0F, 0.0F};
    const Vec3 in_range{8.0F, 0.0F, 0.0F};
    const Vec3 near_place{2.0F, 0.0F, 0.0F};
    // Beyond its reach it closes in, like any monster.
    EXPECT_EQ(decide(ranged_senses(Mode::Idle, far, 4.0F)).mode, Mode::Chase);
    // In its band it winds up where it stands.
    const Decision aim = decide(ranged_senses(Mode::Chase, in_range, 4.0F));
    EXPECT_EQ(aim.mode, Mode::Windup);
    EXPECT_FALSE(aim.walk_to.has_value());
    // Too near: it backs straight away from the player, still facing it.
    const Decision back = decide(ranged_senses(Mode::Chase, near_place, 4.0F));
    EXPECT_EQ(back.mode, Mode::Back);
    EXPECT_EQ(back.face, std::optional<Vec3>(near_place));
    if (!back.walk_to.has_value()) {
        FAIL() << "a monster too near must walk away";
    }
    const Vec3 walk_to = *back.walk_to;
    EXPECT_LT(walk_to.x, 0.0F) << "away from the player at +x";
    EXPECT_GT(len(walk_to - near_place), 4.0F) << "it backs past its keep_distance";
    // Backing away with room again, it attacks.
    EXPECT_EQ(decide(ranged_senses(Mode::Back, in_range, 4.0F)).mode, Mode::Windup);
    // The player gone, it goes home like any monster.
    EXPECT_EQ(decide(ranged_senses(Mode::Back, std::nullopt, 4.0F)).mode, Mode::Idle);
}

TEST(MonsterBrain, ARangedWindupCommitsItsAimWhileAMeleeOneKeepsTracking) {
    const Vec3 target{8.0F, 0.0F, 0.0F};
    Senses ranged = ranged_senses(Mode::Windup, target, 4.0F);
    ranged.timer = 5;
    EXPECT_FALSE(decide(ranged).face.has_value()) << "a ranged monster does not turn through its wind-up";
    ranged.timer = 1;
    const Decision release = decide(ranged);
    EXPECT_TRUE(release.swing);
    EXPECT_FALSE(release.face.has_value());
    Senses melee = senses_of(Mode::Windup, target);
    melee.timer = 5;
    EXPECT_EQ(decide(melee).face, std::optional<Vec3>(target)) << "the rat still faces its bite";
}

TEST(MonsterBrain, ACommittedMeleeStrikeDoesNotTurnThroughItsWindupNorAtTheHit) {
    const Vec3 target{1.0F, 0.0F, 0.0F};
    Senses strike = senses_of(Mode::Windup, target);
    strike.commit_aim = true;
    strike.timer = 5;
    EXPECT_FALSE(decide(strike).face.has_value()) << "it keeps the aim it began with";
    strike.timer = 1;
    const Decision hit = decide(strike);
    EXPECT_TRUE(hit.swing);
    EXPECT_FALSE(hit.face.has_value());
    // The wind-up's first tick still faces the target: that is the aim it commits to.
    Senses start = senses_of(Mode::Chase, target);
    start.commit_aim = true;
    const Decision windup = decide(start);
    EXPECT_EQ(windup.mode, Mode::Windup);
    EXPECT_EQ(windup.face, std::optional<Vec3>(target));
}

TEST(MonsterBrain, BeyondItsLeashItReturnsHomeAndHealsThere) {
    Senses away = senses_of(Mode::Chase, Vec3{20.0F, 0.0F, 0.0F});
    away.position = {12.0F, 0.0F, 0.0F};
    const Decision back = decide(away);
    EXPECT_EQ(back.mode, Mode::Return);
    EXPECT_EQ(back.walk_to, std::optional<Vec3>(Vec3{}));
    // Returning ignores players until home.
    Senses returning = senses_of(Mode::Return, Vec3{1.0F, 0.0F, 0.0F});
    returning.position = {5.0F, 0.0F, 0.0F};
    EXPECT_EQ(decide(returning).mode, Mode::Return);
    const Decision home = decide(senses_of(Mode::Return, std::nullopt));
    EXPECT_TRUE(home.heal);
    EXPECT_EQ(home.mode, Mode::Idle);
}

TEST(MonsterBrain, AnAreaKindCoolingDownStandsFacingAPlayerInReachThenWindsUp) {
    const Vec3 near{1.0F, 0.0F, 0.0F};
    Senses cooling = senses_of(Mode::Chase, near);
    cooling.cooling = true;
    const Decision wait = decide(cooling);
    EXPECT_EQ(wait.mode, Mode::Chase);
    EXPECT_FALSE(wait.walk_to.has_value());
    EXPECT_EQ(wait.face, std::optional<Vec3>(near));
    EXPECT_FALSE(wait.swing);
    // Out of reach it still closes in while cooling.
    const Vec3 far{5.0F, 0.0F, 0.0F};
    Senses closing = senses_of(Mode::Chase, far);
    closing.cooling = true;
    EXPECT_EQ(decide(closing).walk_to, std::optional<Vec3>(far));
    // Cooled down: it winds up.
    EXPECT_EQ(decide(senses_of(Mode::Chase, near)).mode, Mode::Windup);
}

MonsterFragments shards() {
    return MonsterFragments{.from_forward = -0.135F,
                            .from_side = 0.0F,
                            .from_height = 0.61F,
                            .count = 8,
                            .speed = 6.0F,
                            .pitch_degrees = 15.0F,
                            .radius = 0.06F,
                            .flight = 2.5F,
                            .color = {0.6F, 0.85F, 1.0F},
                            .glow = 3.0F};
}

TEST(MonsterBurstRules, TheCircleCountsOnTheGroundPlaneFromTheFeet) {
    const Vec3 feet{1.0F, 0.0F, 1.0F};
    EXPECT_TRUE(in_burst(feet, 2.5F, {3.4F, 0.9F, 1.0F}));
    EXPECT_TRUE(in_burst(feet, 2.5F, {1.0F, 5.0F, 3.5F})) << "height does not count";
    EXPECT_FALSE(in_burst(feet, 2.5F, {3.6F, 0.9F, 1.0F}));
}

TEST(MonsterBurstRules, FragmentsLeaveTheSocketInAnEvenRingOutwardAndUp) {
    // Facing 0 looks along -z: the socket 0.135 m behind the middle is at +z.
    const auto flights = fragment_flights(shards(), {}, 0.0F);
    ASSERT_EQ(flights.size(), 8U);
    const Vec3 from = flights[0].from;
    const Vec3 first = flights[0].velocity;
    EXPECT_NEAR(from.z, 0.135F, 1e-5F);
    EXPECT_NEAR(from.y, 0.61F, 1e-5F);
    EXPECT_TRUE(first.z < 0.0F && first.y > 0.0F) << "the first flies ahead and up";
    EXPECT_NEAR(len(first), 6.0F, 1e-4F);
    Vec3 sum{};
    for (const auto& flight : flights) {
        sum = sum + Vec3{flight.velocity.x, 0.0F, flight.velocity.z};
    }
    EXPECT_LT(len(sum), 1e-3F) << "an even ring cancels out";
}

TEST(MonsterFighting, RestingAndWalkingHomeAreNotFighting) {
    EXPECT_FALSE(is_fighting(Mode::Idle));
    EXPECT_FALSE(is_fighting(Mode::Return));
    for (const Mode mode : {Mode::Notice, Mode::Chase, Mode::Windup, Mode::Recover}) {
        EXPECT_TRUE(is_fighting(mode));
    }
}

MonsterProjectile spit() {
    MonsterProjectile shot;
    shot.muzzle_forward = 0.375F;
    shot.muzzle_height = 0.141F;
    shot.launch_pitch_degrees = 2.0F;
    shot.speed = 9.0F;
    shot.radius = 0.09F;
    shot.flight = 14.0F;
    shot.color = {0.55F, 0.9F, 0.3F};
    shot.glow = 2.5F;
    return shot;
}

TEST(MonsterShots, TheGlobLeavesTheMuzzleInFrontOfTheMonsterAlongItsAim) {
    // Facing 0 looks along -z (the game's convention).
    auto [from, direction] = muzzle(spit(), {}, 0.0F);
    EXPECT_NEAR(from.z, -0.375F, 1e-5F);
    EXPECT_NEAR(from.y, 0.141F, 1e-5F);
    EXPECT_NEAR(from.x, 0.0F, 1e-6F);
    EXPECT_TRUE(direction.z < -0.99F && direction.y > 0.0F);
    // Turned a quarter: the muzzle and the aim turn with it.
    std::tie(from, direction) = muzzle(spit(), {}, std::numbers::pi_v<float> / 2.0F);
    EXPECT_NEAR(from.x, -0.375F, 1e-5F);
    EXPECT_LT(direction.x, -0.99F);
}

TEST(MonsterShots, ASidewaysSocketAndAPitchTurnTheLaunch) {
    MonsterProjectile shot = spit();
    shot.muzzle_side = 0.2F;
    shot.launch_yaw_degrees = 90.0F;
    shot.launch_pitch_degrees = 0.0F;
    const auto [from, direction] = muzzle(shot, {}, 0.0F);
    // Facing 0 looks along -z, so the monster's left is -x.
    EXPECT_NEAR(from.x, -0.2F, 1e-5F);
    EXPECT_LT(direction.x, -0.99F);
}

MonsterSpecialSpots cave_in_spots() {
    return MonsterSpecialSpots{.max_marked = 3, .extra_per_mark = 2, .spacing = 2.2F};
}

TEST(MonsterSpecialRules, TheCooldownLiesBetweenItsTwoNumbersAndVariesByUse) {
    const MonsterSpecial special = burrower().specials[0];
    std::vector<float> picks;
    picks.reserve(20);
    for (std::uint32_t count = 0; count < 20; ++count) {
        picks.push_back(special_cooldown_seconds(special, "monster_mole_1", count));
    }
    for (const float pick : picks) {
        EXPECT_GE(pick, 8.0F);
        EXPECT_LE(pick, 14.0F);
    }
    EXPECT_TRUE(std::ranges::any_of(picks, [&](float pick) { return std::abs(pick - picks[0]) > 0.5F; }));
    EXPECT_EQ(special_cooldown_seconds(special, "monster_mole_1", 3), picks[3]) << "alike on every run";
}

TEST(MonsterSpecialRules, TheTargetAndTheNearestPlayersInRangeAreMarked) {
    const Vec3 monster{};
    const Vec3 target{0.0F, 0.9F, 4.0F};
    const std::vector<Vec3> players{
        {9.0F, 0.9F, 0.0F}, target, {0.0F, 0.9F, 12.0F}, {3.0F, 0.9F, 0.0F}, {-6.0F, 0.9F, 0.0F}};
    EXPECT_EQ(marked_players(std::nullopt, 10.0F, monster, target, players), (std::vector<Vec3>{target}))
        << "one mark without spots";
    EXPECT_EQ(marked_players(cave_in_spots(), 10.0F, monster, target, players),
              (std::vector<Vec3>{target, players[3], players[4]}))
        << "the target first, then the nearest in range, three in all";
}

TEST(MonsterSpecialRules, ExtraSpotsLieOnTheLineThroughEachMarkBeyondAndBeforeIt) {
    const auto spots = special_spots(cave_in_spots(), {}, {{0.0F, 0.0F, 5.0F}, {4.0F, 0.2F, 0.0F}});
    const std::vector<Vec3> expected{{0.0F, 0.0F, 5.0F}, {0.0F, 0.0F, 7.2F}, {0.0F, 0.0F, 2.8F},
                                     {4.0F, 0.2F, 0.0F}, {6.2F, 0.2F, 0.0F}, {1.8F, 0.2F, 0.0F}};
    ASSERT_EQ(spots.size(), expected.size());
    for (std::size_t index = 0; index < spots.size(); ++index) {
        EXPECT_LT(distance_between(spots[index], expected[index]), 1e-5F) << index;
    }
    EXPECT_EQ(special_spots(std::nullopt, {}, {expected[0]}), (std::vector<Vec3>{expected[0]}));
}

TEST(MonsterSpecialRules, EveryMarkedPlayerCanStepOutOfEverySpotWithinAFewSteps) {
    // The rule "never more than can be dodged": whatever the players' places, a marked player leaves all spots within
    // 2 m (the Cave-In's 1.1 m circles; a player walks about 9 m in its 2 s telegraph).
    const float radius = 1.1F;
    const std::vector<std::vector<Vec3>> layouts{{{0.0F, 0.0F, 5.0F}},
                                                 {{0.0F, 0.0F, 5.0F}, {1.5F, 0.0F, 5.0F}},
                                                 {{-1.5F, 0.0F, 5.0F}, {0.0F, 0.0F, 5.0F}, {1.5F, 0.0F, 5.0F}},
                                                 {{0.0F, 0.0F, 4.0F}, {0.0F, 0.0F, 6.0F}, {0.0F, 0.0F, 8.0F}},
                                                 {{3.0F, 0.0F, 3.0F}, {-3.0F, 0.0F, 3.0F}, {0.0F, 0.0F, 6.0F}}};
    for (const auto& marks : layouts) {
        const auto spots = special_spots(cave_in_spots(), {}, marks);
        for (const Vec3& mark : marks) {
            EXPECT_LE(escape_distance(spots, radius, mark), 2.0F);
        }
    }
    // A lone mark: a step just past the circle to its side.
    const auto lone = special_spots(cave_in_spots(), {}, {{0.0F, 0.0F, 5.0F}});
    EXPECT_LE(escape_distance(lone, radius, {0.0F, 0.0F, 5.0F}), radius + 0.06F);
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
