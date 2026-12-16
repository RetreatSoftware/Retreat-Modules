// A kind's own sounds. Replaces the unit tests of src/sounds.rs, one each:
// the_first_sight_is_silent_even_mid_windup, the_bite_is_a_telegraph_at_the_windup_and_a_snap_at_the_hit,
// hurts_and_chitters_are_heard_on_each_rise_never_on_a_rewind,
// the_alert_cry_plays_on_each_new_fight_and_the_death_cry_once, a_dead_monster_does_not_telegraph,
// the_special_cue_plays_its_ticks_after_the_start_once_and_never_on_a_late_first_sight,
// chitters_only_while_idle_or_walking_home, chitter_gaps_spread_around_the_kinds_spacing_and_differ_between_rats;
// and the integration tests of tests/monsters/sounds.rs:
// the_hiss_starts_with_the_windup_and_the_snap_lands_with_the_damage,
// a_hit_that_hurts_cries_and_a_killing_or_empty_hit_does_not,
// an_idle_rat_chitters_now_and_then_nearby_and_never_while_chasing, invalid_sounds_are_reported_naming_the_field.
#include "retreat_module_monsters/sounds.hpp"

#include <algorithm>

#include "harness.hpp"
#include "retreat_engine_api/sound.hpp"

namespace retreat::modules_monsters::testing {
namespace {

using Kind = MonsterSound::Kind;

Monster rat(Mode mode, std::uint32_t swings, std::uint32_t hurts, std::uint32_t chitters) {
    Monster monster;
    monster.kind = "rat";
    monster.spot = "a";
    monster.mode = mode;
    monster.swings = swings;
    monster.hurts = hurts;
    monster.chitters = chitters;
    return monster;
}

using Sounds = std::vector<MonsterSound>;

TEST(MonsterSoundRules, TheFirstSightIsSilentEvenMidWindup) {
    const auto first = monster_sounds(std::nullopt, rat(Mode::Windup, 3, 2, 5), true, std::nullopt);
    EXPECT_TRUE(first.sounds.empty());
    EXPECT_EQ(first.memory.windup_of, 4U);
    const auto again = monster_sounds(first.memory, rat(Mode::Windup, 3, 2, 5), true, std::nullopt);
    EXPECT_TRUE(again.sounds.empty()) << "the same wind-up is not heard late";
}

TEST(MonsterSoundRules, TheBiteIsATelegraphAtTheWindupAndASnapAtTheHit) {
    const auto chasing = monster_sounds(std::nullopt, rat(Mode::Chase, 0, 0, 0), true, std::nullopt);
    const auto start = monster_sounds(chasing.memory, rat(Mode::Windup, 0, 0, 0), true, std::nullopt);
    EXPECT_EQ(start.sounds, (Sounds{{Kind::BiteWindup, 1}}));
    const auto during = monster_sounds(start.memory, rat(Mode::Windup, 0, 0, 0), true, std::nullopt);
    EXPECT_TRUE(during.sounds.empty()) << "once per wind-up";
    const auto hit = monster_sounds(during.memory, rat(Mode::Recover, 1, 0, 0), true, std::nullopt);
    EXPECT_EQ(hit.sounds, (Sounds{{Kind::Bite, 1}}));
    const auto next = monster_sounds(hit.memory, rat(Mode::Windup, 1, 0, 0), true, std::nullopt);
    EXPECT_EQ(next.sounds, (Sounds{{Kind::BiteWindup, 2}}));
}

TEST(MonsterSoundRules, HurtsAndChittersAreHeardOnEachRiseNeverOnARewind) {
    const auto seen = monster_sounds(std::nullopt, rat(Mode::Idle, 0, 0, 0), true, std::nullopt);
    const auto rise = monster_sounds(seen.memory, rat(Mode::Idle, 0, 1, 1), true, std::nullopt);
    EXPECT_EQ(rise.sounds, (Sounds{{Kind::Hurt, 1}, {Kind::Chitter, 1}}));
    const auto rewound = monster_sounds(rise.memory, rat(Mode::Idle, 0, 0, 0), true, std::nullopt);
    EXPECT_TRUE(rewound.sounds.empty());
    const auto again = monster_sounds(rewound.memory, rat(Mode::Idle, 0, 1, 1), true, std::nullopt);
    EXPECT_TRUE(again.sounds.empty()) << "a count already heard is not heard again";
}

TEST(MonsterSoundRules, TheAlertCryPlaysOnEachNewFightAndTheDeathCryOnce) {
    auto seen = monster_sounds(std::nullopt, rat(Mode::Idle, 0, 0, 0), true, std::nullopt);
    auto step = [&](Mode mode, bool alive) {
        seen = monster_sounds(seen.memory, rat(mode, 0, 0, 0), alive, std::nullopt);
        return seen.sounds;
    };
    EXPECT_EQ(step(Mode::Chase, true), (Sounds{{Kind::Notice, 1}}));
    EXPECT_TRUE(step(Mode::Chase, true).empty()) << "once per fight";
    step(Mode::Return, true);
    EXPECT_EQ(step(Mode::Chase, true), (Sounds{{Kind::Notice, 2}}));
    EXPECT_EQ(step(Mode::Chase, false), (Sounds{{Kind::Death, 0}}));
    EXPECT_TRUE(step(Mode::Chase, false).empty()) << "once";
}

TEST(MonsterSoundRules, ADeadMonsterDoesNotTelegraph) {
    const auto seen = monster_sounds(std::nullopt, rat(Mode::Chase, 0, 0, 0), true, std::nullopt);
    const auto dead = monster_sounds(seen.memory, rat(Mode::Windup, 0, 0, 0), false, std::nullopt);
    EXPECT_EQ(dead.sounds, (Sounds{{Kind::Death, 0}})) << "no telegraph";
}

TEST(MonsterSoundRules, TheSpecialCuePlaysItsTicksAfterTheStartOnceAndNeverOnALateFirstSight) {
    const auto special = [](std::uint32_t specials) {
        Monster monster = rat(Mode::Special, 0, 0, 0);
        monster.specials = specials;
        return monster;
    };
    auto memory = monster_sounds(std::nullopt, rat(Mode::Chase, 0, 0, 0), true, 3).memory;
    std::vector<Sounds> heard;
    for (int tick = 0; tick < 6; ++tick) {
        auto next = monster_sounds(memory, special(0), true, 3);
        heard.push_back(next.sounds);
        memory = next.memory;
    }
    EXPECT_EQ(heard[0], (Sounds{{Kind::SpecialStart, 1}}));
    EXPECT_TRUE(heard[1].empty() && heard[2].empty());
    EXPECT_EQ(heard[3], (Sounds{{Kind::SpecialCue, 1}})) << "3 ticks after the start";
    EXPECT_TRUE(heard[4].empty() && heard[5].empty()) << "once";
    // The next special counts again from its own start.
    const auto landed = monster_sounds(memory, rat(Mode::SpecialRecover, 0, 0, 0), true, 3);
    EXPECT_TRUE(landed.sounds.empty());
    memory = landed.memory;
    int cues = 0;
    for (int tick = 0; tick < 5; ++tick) {
        auto next = monster_sounds(memory, special(1), true, 3);
        if (std::ranges::contains(next.sounds, MonsterSound{.kind = Kind::SpecialCue, .number = 2})) {
            EXPECT_EQ(tick, 3);
            ++cues;
        }
        memory = next.memory;
    }
    EXPECT_EQ(cues, 1);
    // A first sight mid-special stays silent for that special.
    auto late = monster_sounds(std::nullopt, special(4), true, 3).memory;
    for (int tick = 0; tick < 6; ++tick) {
        auto next = monster_sounds(late, special(4), true, 3);
        EXPECT_TRUE(next.sounds.empty());
        late = next.memory;
    }
}

TEST(MonsterSoundRules, ChittersOnlyWhileIdleOrWalkingHome) {
    EXPECT_TRUE(chitters_while(Mode::Idle));
    EXPECT_TRUE(chitters_while(Mode::Return));
    for (const Mode mode : {Mode::Notice, Mode::Chase, Mode::Windup, Mode::Recover}) {
        EXPECT_FALSE(chitters_while(mode));
    }
}

TEST(MonsterSoundRules, ChitterGapsSpreadAroundTheKindsSpacingAndDifferBetweenRats) {
    const std::uint32_t every = 400;
    std::vector<std::uint32_t> gaps;
    gaps.reserve(50);
    for (std::uint32_t count = 0; count < 50; ++count) {
        gaps.push_back(chitter_gap_ticks(every, "monster_r1_1", count));
    }
    EXPECT_TRUE(std::ranges::all_of(gaps, [](std::uint32_t gap) { return gap >= 300 && gap <= 500; }));
    EXPECT_TRUE(std::ranges::any_of(gaps, [&](std::uint32_t gap) { return gap != gaps[0]; })) << "they vary";
    EXPECT_NE(chitter_gap_ticks(every, "monster_r1_1", 0), chitter_gap_ticks(every, "monster_r2_1", 0))
        << "two rats are not in step";
    EXPECT_EQ(chitter_gap_ticks(0, "x", 0), 1U) << "never every tick at 0";
    std::vector<std::size_t> variants;
    variants.reserve(20);
    for (std::uint32_t count = 0; count < 20; ++count) {
        variants.push_back(chitter_variant(2, "monster_r1_1", count));
    }
    EXPECT_TRUE(std::ranges::contains(variants, 0U) && std::ranges::contains(variants, 1U));
    EXPECT_EQ(chitter_variant(0, "x", 3), 0U);
}

// The integration tests, on a rat that makes every sound.
SoundCue cue(const std::string& name) {
    return SoundCue{.path = "sounds/" + name + ".wav", .volume = 0.5F};
}

MonsterKind sounding_rat() {
    MonsterKind kind = giant_rat();
    kind.sounds.bite_windup = cue("rat_hiss");
    kind.sounds.bite = cue("rat_bite");
    kind.sounds.hurt = cue("rat_hit");
    kind.sounds.idle = {cue("rat_idle_1"), cue("rat_idle_2")};
    kind.sounds.idle_every_seconds = 1.0F;
    kind.sounds.idle_reach = 15.0F;
    return kind;
}

std::vector<api::SoundEvent> take(MonstersApp& app) {
    return std::exchange(app.world().resource<api::SoundEvents>().requests, {});
}

std::vector<std::string> ids(const std::vector<api::SoundEvent>& events) {
    std::vector<std::string> found;
    found.reserve(events.size());
    for (const auto& event : events) {
        found.push_back(event.id);
    }
    return found;
}

TEST(MonsterSounds, TheHissStartsWithTheWindupAndTheSnapLandsWithTheDamage) {
    MonstersApp app({sounding_rat()}, true);
    app.ticks();
    const api::Entity ada = app.player(501.0F);
    app.ticks(41);
    app.ok("assert.monster_mode den windup");
    const auto start = take(app);
    EXPECT_EQ(ids(start), (std::vector<std::string>{"monster_bite_windup/monster_den_1/1"}));
    ASSERT_FALSE(start.empty());
    EXPECT_EQ(start[0].path, "sounds/rat_hiss.wav");
    EXPECT_TRUE(start[0].at.has_value()) << "heard where the rat is";
    app.ticks(31);
    EXPECT_TRUE(take(app).empty()) << "nothing more during the wind-up";
    app.ticks();
    const auto& hits = app.world().resource<Seen>().hits;
    ASSERT_EQ(hits.size(), 1U);
    EXPECT_EQ(hits[0].first, ada);
    const auto snap = take(app);
    EXPECT_EQ(ids(snap), (std::vector<std::string>{"monster_bite/monster_den_1/1"})) << "in the damage's tick";
    ASSERT_FALSE(snap.empty());
    EXPECT_EQ(snap[0].path, "sounds/rat_bite.wav");
}

void hit_rat(MonstersApp& app, std::uint32_t amount, std::uint32_t remaining) {
    const api::Entity rat = app.entity("monster_den_1");
    gameplay_api::write_message(app.world(), gameplay_api::HitApplied{.target = rat,
                                                                      .attacker = std::nullopt,
                                                                      .amount = amount,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .blocked = false,
                                                                      .remaining = remaining});
    if (remaining == 0) {
        gameplay_api::write_message(app.world(),
                                    gameplay_api::CombatantDied{.victim = rat,
                                                                .faction = gameplay_api::CombatFaction::monster(),
                                                                .killer = std::nullopt,
                                                                .position = {500.0F, 0.3F, 0.0F}});
    }
    app.ticks();
}

TEST(MonsterSounds, AHitThatHurtsCriesAndAKillingOrEmptyHitDoesNot) {
    MonstersApp app({sounding_rat()}, true);
    app.ticks(2);
    (void)take(app);
    hit_rat(app, 5, 20);
    EXPECT_EQ(ids(take(app)), (std::vector<std::string>{"monster_hurt/monster_den_1/1"}));
    hit_rat(app, 0, 20);
    EXPECT_TRUE(take(app).empty()) << "no points taken, no cry";
    hit_rat(app, 20, 0);
    EXPECT_EQ(app.world().get<const Monster>(app.entity("monster_den_1")).hurts, 1U);
    const auto rest = ids(take(app));
    EXPECT_FALSE(std::ranges::any_of(rest, [](const std::string& id) { return id.starts_with("monster_hurt"); }))
        << "the death is the health module's sound";
}

TEST(MonsterSounds, AnIdleRatChittersNowAndThenNearbyAndNeverWhileChasing) {
    MonstersApp app({sounding_rat()}, true);
    app.ticks();
    (void)take(app);
    // Ten seconds alone at home: one chitter about every second (0.75 to 1.25 s apart).
    std::vector<int> ticks_of;
    for (int at = 0; at < 640; ++at) {
        app.ticks();
        for (const auto& event : take(app)) {
            EXPECT_TRUE(event.id.starts_with("monster_idle/monster_den_1/")) << event.id;
            EXPECT_NE(event.path.find("rat_idle_"), std::string::npos);
            if (!event.at.has_value()) {
                FAIL() << "the idle sound must be heard at a place";
            }
            EXPECT_EQ(event.at->reach, 15.0F) << "heard only nearby";
            ticks_of.push_back(at);
        }
    }
    EXPECT_GE(ticks_of.size(), 8U);
    EXPECT_LE(ticks_of.size(), 13U);
    for (std::size_t index = 1; index < ticks_of.size(); ++index) {
        const int gap = ticks_of[index] - ticks_of[index - 1];
        EXPECT_GE(gap, 48);
        EXPECT_LE(gap, 80);
    }
    EXPECT_EQ(app.world().get<const Monster>(app.entity("monster_den_1")).chitters, ticks_of.size());
    // Chasing and biting: no chitter for ten seconds.
    app.player(501.0F);
    for (int tick = 0; tick < 640; ++tick) {
        app.ticks();
        const auto heard = ids(take(app));
        EXPECT_FALSE(std::ranges::any_of(heard, [](const std::string& id) { return id.starts_with("monster_idle"); }))
            << "no chitter while it fights";
    }
}

TEST(MonsterSounds, InvalidSoundsAreReportedNamingTheField) {
    MonsterKind kind = sounding_rat();
    kind.sounds.idle_every_seconds = 0.0F;
    kind.sounds.idle_reach = 2.0F;
    kind.sounds.hurt = SoundCue{.path = "sounds/rat_hit.wav", .volume = -1.0F};
    MonstersConfig config;
    config.kinds = {kind};
    std::string problems;
    for (const std::string& problem : config.problems()) {
        problems += problem + "\n";
    }
    for (const char* expected : {"sounds.hurt", "sounds.idle_every_seconds", "sounds.idle_reach"}) {
        EXPECT_NE(problems.find(expected), std::string::npos) << expected << ": " << problems;
    }
    MonstersConfig silent;
    silent.kinds = {giant_rat()};
    EXPECT_TRUE(silent.problems().empty()) << "the default is silent and valid";
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
