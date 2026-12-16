// Replaces the unit tests of `animate.rs`: gaits_follow_ground_speed_at_rate_speed_over_authored_speed,
// standing_it_idles_and_moving_it_crossfades_into_the_gait,
// the_bite_starts_with_the_windup_and_its_hit_time_lands_at_the_windup_end,
// a_hit_flinches_the_whole_body_standing_and_the_head_over_a_run,
// a_hit_in_the_bites_recovery_flinches_the_head_over_the_bite_without_cutting_it,
// a_hit_in_the_windup_waits_and_flinches_the_head_at_the_bites_hit_time,
// a_special_plays_its_parts_on_the_servers_clock_and_holds_hidden_between_them,
// death_during_a_special_ends_it_with_the_death_clip, noticing_plays_notice_and_death_holds_its_last_frame,
// a_frozen_animator_holds_and_a_pose_shows_one_clip_alone.
#include "retreat_module_monsters/animate.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace retreat::modules_monsters {
namespace {

constexpr float tick = 1.0F / 64.0F;

// The value, or a blank one (which then fails the expectation on it): checked access tidy accepts after an ASSERT.
template <class T>
T or_blank(const std::optional<T>& value) {
    return value.value_or(T{});
}

MonsterClip clip(const std::string& name, float seconds) {
    return {.name = name, .seconds = seconds};
}

// The giant rat's numbers (`giant_rat_animations.json`).
MonsterClips rat() {
    MonsterClips clips;
    clips.idle = clip("idle", 3.0F);
    clips.walk = {.clip = clip("walk", 0.3667F), .speed = 1.5F};
    clips.run = MonsterGait{.clip = clip("run", 0.3333F), .speed = 4.5F};
    clips.walk_from = 0.3F;
    clips.run_from = 3.0F;
    clips.attack = MonsterAttackClip{.clip = clip("bite", 1.1F), .hit_seconds = 0.5F};
    clips.hit = MonsterHitClip{.clip = clip("hit", 0.4667F), .moving_mask = "head"};
    clips.notice = clip("notice", 0.6F);
    clips.death = clip("death", 1.2F);
    clips.crossfade_seconds = 0.15F;
    return clips;
}

MonsterAnimInput input(float speed, Mode mode, std::uint32_t health) {
    return {
        .speed = speed, .mode = mode, .health = health, .windup_seconds = 0.5F, .notice_seconds = 0.6F, .special = 0};
}

void run(MonsterAnimator& animator, const MonsterClips& clips, const MonsterAnimInput& at, std::uint32_t ticks) {
    for (std::uint32_t index = 0; index < ticks; ++index) {
        animator.step(clips, at, tick);
    }
}

// The strongest clip of a layer and its time (empty: nothing).
std::optional<std::pair<std::string, float>> top(const MonsterAnimator& animator, MonsterLayer layer) {
    const MonsterLayerClip* entry = animator.strongest(layer);
    if (entry == nullptr) {
        return std::nullopt;
    }
    return std::pair{entry->clip, entry->time};
}

std::string top_clip(const MonsterAnimator& animator, MonsterLayer layer) {
    const auto found = top(animator, layer);
    return found ? found->first : std::string("nothing");
}

TEST(MonsterAnimate, GaitsFollowGroundSpeedAtRateSpeedOverAuthoredSpeed) {
    const MonsterClips clips = rat();
    EXPECT_FALSE(gait_for(clips, 0.1F, Mode::Idle).has_value());
    const auto walk = gait_for(clips, 1.5F, Mode::Return);
    ASSERT_TRUE(walk.has_value());
    EXPECT_EQ(or_blank(walk).clip, "walk");
    EXPECT_EQ(or_blank(walk).rate, 1.0F);
    const auto slow = gait_for(clips, 0.75F, Mode::Return);
    ASSERT_TRUE(slow.has_value());
    EXPECT_LT(std::fabs(or_blank(slow).rate - 0.5F), 1e-6F);
    const auto running = gait_for(clips, 4.5F, Mode::Chase);
    ASSERT_TRUE(running.has_value());
    EXPECT_EQ(or_blank(running).clip, "run");
    EXPECT_EQ(or_blank(running).rate, 1.0F);
    const auto slower = gait_for(clips, 3.6F, Mode::Chase);
    ASSERT_TRUE(slower.has_value());
    EXPECT_LT(std::fabs(or_blank(slower).rate - 0.8F), 1e-6F);
}

TEST(MonsterAnimate, StandingItIdlesAndMovingItCrossfadesIntoTheGait) {
    const MonsterClips clips = rat();
    MonsterAnimator animator;
    run(animator, clips, input(0.0F, Mode::Idle, 25), 4);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "idle");
    run(animator, clips, input(4.5F, Mode::Chase, 25), 4);
    // Mid crossfade: both show.
    EXPECT_EQ(animator.playing(MonsterLayer::Base).size(), 2U);
    run(animator, clips, input(4.5F, Mode::Chase, 25), 10);
    EXPECT_EQ(animator.playing(MonsterLayer::Base).size(), 1U);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "run");
}

TEST(MonsterAnimate, TheBiteStartsWithTheWindupAndItsHitTimeLandsAtTheWindupEnd) {
    const MonsterClips clips = rat();
    MonsterAnimator animator;
    run(animator, clips, input(4.5F, Mode::Chase, 25), 20);
    // The server applies the bite 32 ticks (0.5 s) after the tick its wind-up began: the frame of that tick shows the
    // clip's start, 32 frames later its hit time.
    run(animator, clips, input(0.0F, Mode::Windup, 25), 1 + 32);
    const auto bite = top(animator, MonsterLayer::Base);
    ASSERT_TRUE(bite.has_value());
    EXPECT_EQ(or_blank(bite).first, "bite");
    EXPECT_LT(std::fabs(or_blank(bite).second - 0.5F), 1e-4F) << "bite at " << or_blank(bite).second << " s at the hit";
    // A faster wind-up plays the clip faster so the hit still lands at its end.
    MonsterAnimator quick;
    MonsterAnimInput fast = input(0.0F, Mode::Chase, 25);
    quick.step(clips, fast, tick);
    fast.mode = Mode::Windup;
    fast.windup_seconds = 0.25F;
    run(quick, clips, fast, 1 + 16);
    const auto quick_bite = top(quick, MonsterLayer::Base);
    ASSERT_TRUE(quick_bite.has_value());
    EXPECT_LT(std::fabs(or_blank(quick_bite).second - 0.5F), 1e-4F) << or_blank(quick_bite).second;
    // Recovery plays the rest; a hit meanwhile does not cut it.
    run(animator, clips, input(0.0F, Mode::Recover, 20), 10);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "bite");
    run(animator, clips, input(0.0F, Mode::Recover, 20), 28);
    run(animator, clips, input(0.0F, Mode::Chase, 20), 20);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "idle");
}

TEST(MonsterAnimate, AHitFlinchesTheWholeBodyStandingAndTheHeadOverARun) {
    const MonsterClips clips = rat();
    MonsterAnimator standing;
    run(standing, clips, input(0.0F, Mode::Idle, 25), 3);
    run(standing, clips, input(0.0F, Mode::Idle, 20), 12);
    EXPECT_EQ(top_clip(standing, MonsterLayer::Base), "hit");
    MonsterAnimator running;
    run(running, clips, input(4.5F, Mode::Chase, 25), 3);
    run(running, clips, input(4.5F, Mode::Chase, 20), 12);
    EXPECT_EQ(top_clip(running, MonsterLayer::Base), "run");
    EXPECT_EQ(top_clip(running, MonsterLayer::Head), "hit");
    bool masked = false;
    for (const auto& playback : running.playback(clips)) {
        masked = masked || (playback.clip == "hit" && playback.mask == std::optional<std::string>("head"));
    }
    EXPECT_TRUE(masked);
    // The flinch ends with its clip.
    run(running, clips, input(4.5F, Mode::Chase, 20), 40);
    EXPECT_TRUE(running.playing(MonsterLayer::Head).empty());
}

// A rat that has bitten once (base: the bite, `ticks` after its wind-up began, health 25).
MonsterAnimator biting(std::uint32_t ticks) {
    const MonsterClips clips = rat();
    MonsterAnimator animator;
    run(animator, clips, input(0.0F, Mode::Chase, 25), 20);
    run(animator, clips, input(0.0F, Mode::Windup, 25), 1 + ticks);
    return animator;
}

TEST(MonsterAnimate, AHitInTheBitesRecoveryFlinchesTheHeadOverTheBiteWithoutCuttingIt) {
    const MonsterClips clips = rat();
    MonsterAnimator animator = biting(32);
    EXPECT_EQ(attack_phase(clips, animator.action), AttackPhase::Recovery);
    const float bite_before = or_blank(top(animator, MonsterLayer::Base)).second;
    run(animator, clips, input(0.0F, Mode::Recover, 20), 6);
    const auto base = top(animator, MonsterLayer::Base);
    ASSERT_TRUE(base.has_value());
    EXPECT_EQ(or_blank(base).first, "bite") << "the bite keeps playing";
    EXPECT_GT(or_blank(base).second, bite_before) << "the bite moves on";
    EXPECT_EQ(top_clip(animator, MonsterLayer::Head), "hit");
    bool masked = false;
    for (const auto& playback : animator.playback(clips)) {
        masked = masked || (playback.clip == "hit" && playback.mask == std::optional<std::string>("head"));
    }
    EXPECT_TRUE(masked);
}

TEST(MonsterAnimate, AHitInTheWindupWaitsAndFlinchesTheHeadAtTheBitesHitTime) {
    const MonsterClips clips = rat();
    MonsterAnimator animator = biting(10);
    EXPECT_EQ(attack_phase(clips, animator.action), AttackPhase::Windup);
    // Hit 11 ticks into the wind-up: nothing shows until the hit time (tick 32).
    run(animator, clips, input(0.0F, Mode::Windup, 20), 21);
    EXPECT_TRUE(animator.flinch_waiting);
    EXPECT_TRUE(animator.playing(MonsterLayer::Head).empty()) << "the telegraph stays clean";
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "bite");
    // The hit tick: the flinch starts on the head, the bite plays on underneath.
    run(animator, clips, input(0.0F, Mode::Recover, 20), 1);
    EXPECT_FALSE(animator.flinch_waiting);
    ASSERT_TRUE(animator.head_action.has_value());
    EXPECT_EQ(or_blank(animator.head_action).clip, "hit");
    run(animator, clips, input(0.0F, Mode::Recover, 20), 6);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Head), "hit");
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "bite");
    // A new wind-up ends a flinch still playing (its telegraph stays clean too).
    run(animator, clips, input(0.0F, Mode::Chase, 20), 1);
    run(animator, clips, input(0.0F, Mode::Windup, 20), 12);
    EXPECT_TRUE(animator.playing(MonsterLayer::Head).empty());
}

// The ironclaw mole's ambush: burrow (1.3 s) from the start, emerge (1.6 s) from 1.6 s, hit 2.0 s.
MonsterClips burrower() {
    MonsterClips clips = rat();
    clips.specials = {
        MonsterSpecialClips{.parts = {MonsterSpecialPart{.clip = clip("burrow", 1.3F), .starts_at = 0.0F},
                                      MonsterSpecialPart{.clip = clip("emerge", 1.6F), .starts_at = 1.6F}},
                            .hit_seconds = 2.0F}};
    return clips;
}

TEST(MonsterAnimate, ASpecialPlaysItsPartsOnTheServersClockAndHoldsHiddenBetweenThem) {
    const MonsterClips clips = burrower();
    MonsterAnimator animator;
    run(animator, clips, input(0.0F, Mode::Chase, 300), 4);
    // The start tick starts the first part at its first frame (it then fades in).
    run(animator, clips, input(0.0F, Mode::Special, 300), 1);
    ASSERT_TRUE(animator.action.has_value()) << "the special plays";
    EXPECT_EQ(or_blank(animator.action).clip, "burrow");
    EXPECT_EQ(or_blank(animator.action).time, 0.0F);
    // 1.5 s in: burrow ended, its last (hidden) frame holds until emerge starts.
    run(animator, clips, input(0.0F, Mode::Special, 300), 96);
    auto shown = top(animator, MonsterLayer::Base);
    ASSERT_TRUE(shown.has_value());
    EXPECT_EQ(or_blank(shown).first, "burrow");
    EXPECT_LT(std::fabs(or_blank(shown).second - 1.3F), 1e-4F) << or_blank(shown).second;
    // At the hit (128 ticks after the start) emerge shows its own hit time, 0.4 s.
    run(animator, clips, input(0.0F, Mode::Special, 300), 32);
    shown = top(animator, MonsterLayer::Base);
    ASSERT_TRUE(shown.has_value());
    EXPECT_EQ(or_blank(shown).first, "emerge");
    EXPECT_LT(std::fabs(or_blank(shown).second - 0.4F), 1e-3F)
        << "emerge at " << or_blank(shown).second << " s at the hit";
    // Recovery plays emerge out; a hit meanwhile does not cut it.
    run(animator, clips, input(0.0F, Mode::SpecialRecover, 280), 30);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "emerge");
    run(animator, clips, input(0.0F, Mode::SpecialRecover, 280), 60);
    run(animator, clips, input(0.0F, Mode::Chase, 280), 20);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "idle");
}

TEST(MonsterAnimate, DeathDuringASpecialEndsItWithTheDeathClip) {
    const MonsterClips clips = burrower();
    MonsterAnimator animator;
    run(animator, clips, input(0.0F, Mode::Chase, 300), 2);
    run(animator, clips, input(0.0F, Mode::Special, 300), 20);
    run(animator, clips, input(0.0F, Mode::Special, 0), 20);
    EXPECT_FALSE(animator.special_seconds.has_value());
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "death");
}

TEST(MonsterAnimate, NoticingPlaysNoticeAndDeathHoldsItsLastFrame) {
    const MonsterClips clips = rat();
    MonsterAnimator animator;
    run(animator, clips, input(0.0F, Mode::Idle, 25), 3);
    run(animator, clips, input(0.0F, Mode::Notice, 25), 15);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "notice");
    // The chase starts at the notice's end: the run takes over.
    run(animator, clips, input(4.5F, Mode::Chase, 25), 20);
    EXPECT_EQ(top_clip(animator, MonsterLayer::Base), "run");
    run(animator, clips, input(0.0F, Mode::Chase, 0), 200);
    const auto death = top(animator, MonsterLayer::Base);
    ASSERT_TRUE(death.has_value());
    EXPECT_EQ(or_blank(death).first, "death");
    EXPECT_LT(std::fabs(or_blank(death).second - 1.2F), 1e-4F) << "held at " << or_blank(death).second;
}

TEST(MonsterAnimate, AFrozenAnimatorHoldsAndAPoseShowsOneClipAlone) {
    const MonsterClips clips = rat();
    MonsterAnimator animator;
    run(animator, clips, input(4.5F, Mode::Chase, 25), 10);
    animator.frozen = true;
    const MonsterAnimator before = animator;
    run(animator, clips, input(4.5F, Mode::Chase, 25), 10);
    EXPECT_EQ(animator.layers, before.layers);
    animator.posed = std::pair{std::string("bite"), 0.5F};
    const auto list = animator.playback(clips);
    ASSERT_EQ(list.size(), 1U);
    EXPECT_EQ(list[0].clip, "bite");
    EXPECT_EQ(list[0].time, std::optional<float>(0.5F));
}

}  // namespace
}  // namespace retreat::modules_monsters
