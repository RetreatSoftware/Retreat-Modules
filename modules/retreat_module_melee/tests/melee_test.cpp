// Replaces the tests of `tests/melee/main.rs`: the melee module in an app with a stand-in caster.
#include <gtest/gtest.h>

#include "fixture.hpp"
#include "retreat_engine_api/error.hpp"

namespace retreat::modules_melee {
namespace {

using namespace testing;  // NOLINT(google-build-using-namespace): the fixture
using gameplay_api::EquipSlot;

TEST(Melee, BareHandsHitWhatTheSwingTouchesAndCostStamina) {
    MeleeApp app;
    app.send(away);
    EXPECT_TRUE(app.hits().empty());
    app.ok("assert.melee_swings ada 1");
    EXPECT_EQ(app.world().get<const gameplay_api::Vitals>(app.ada).stamina(), 25U);
    app.tick(fists_long_recovery);
    app.send(at_rat);
    ASSERT_EQ(app.hits().size(), 1U);
    EXPECT_EQ(app.hits()[0].first, app.rat);
    EXPECT_EQ(app.hits()[0].second, 4U);
    // Not ready yet: the swing is ignored.
    app.send(at_rat);
    app.ok("assert.melee_swings ada 2");
}

TEST(Melee, WithoutStaminaThereIsNoSwing) {
    MeleeApp app;
    app.world().add<gameplay_api::Vitals>(app.ada, gameplay_api::Vitals::full(4, 0));
    app.send(at_rat);
    app.ok("assert.melee_swings ada 0");
    EXPECT_TRUE(app.hits().empty());
}

TEST(Melee, ATwoHandedWeaponHitsHarderScaledByPower) {
    MeleeApp app;
    app.equip("axe", EquipSlot::MainHand);
    gameplay_api::CharacterStats stats{};
    stats.melee_power = 150;
    app.world().add<gameplay_api::CharacterStats>(app.ada, stats);
    app.send(at_rat);
    ASSERT_EQ(app.hits().size(), 1U);
    EXPECT_EQ(app.hits()[0].second, 30U);
    EXPECT_EQ(app.world().get<const gameplay_api::Vitals>(app.ada).stamina(), 15U);
}

TEST(Melee, AShieldRaisesTheGuardWhichDrainsStaminaAndStopsSwings) {
    MeleeApp app;
    app.send("melee.guard 1");
    app.ok("assert.guard ada down");
    app.equip("shield", EquipSlot::OffHand);
    app.send("melee.guard 1");
    app.ok("assert.guard ada up");
    const auto guard = app.world().get<const gameplay_api::Guard>(app.ada);
    EXPECT_EQ(guard.arc_degrees, 120.0F);
    EXPECT_EQ(guard.stamina_per_block, 10U);
    app.send(at_rat);
    app.ok("assert.melee_swings ada 0");
    // 30 stamina at 6 per second: down within six seconds.
    app.tick(64 * 6);
    app.ok("assert.guard ada down");
    app.send("melee.guard 0");
    app.ok("assert.guard ada down");
}

TEST(Melee, ASwingWhileSprintingStopsTheSprintAndHoldsTheSwingerStill) {
    MeleeApp app;
    app.world().add<gameplay_api::Sprinting>(app.ada, gameplay_api::Sprinting{.sprinting = true});
    app.send(at_rat);
    app.ok("assert.melee_swings ada 1");
    EXPECT_TRUE(app.world().has<gameplay_api::StopSprint>(app.ada));
    const auto slow = app.world().get<const gameplay_api::AttackSlow>(app.ada);
    EXPECT_EQ(slow.ticks_left, fists_long_recovery);
    EXPECT_EQ(slow.speed_percent, 0U);
}

TEST(Melee, ASwingSaysAnAttackStartedWhichEndsAnArrivalProtection) {
    MeleeApp app;
    app.send(at_rat);
    ASSERT_EQ(app.world().resource<Seen>().attackers.size(), 1U);
    EXPECT_EQ(app.world().resource<Seen>().attackers[0], app.ada);
}

TEST(Melee, EachSwingIsHeardOnceFromTheSwinger) {
    MeleeConfig config;
    config.swing_sound = gameplay_api::SoundCue{.path = "sounds/swing.wav", .volume = 0.5F};
    MeleeApp app(config);
    app.tick();
    EXPECT_TRUE(app.heard().empty());
    app.send(away);
    EXPECT_EQ(app.heard(), std::vector<std::string>{"swing/ada/1"});
    app.tick(fists_long_recovery);
    EXPECT_TRUE(app.heard().empty());
    app.send(away);
    EXPECT_EQ(app.heard(), std::vector<std::string>{"swing/ada/2"});
}

TEST(Melee, SwingsAreSilentByDefault) {
    MeleeApp app;
    app.send(away);
    app.ok("assert.melee_swings ada 1");
    EXPECT_TRUE(app.heard().empty());
}

TEST(Melee, ATooLoudSwingNamesItsField) {
    MeleeConfig config;
    config.swing_sound = gameplay_api::SoundCue{.path = "sounds/swing.wav", .volume = 99.0F};
    try {
        const MeleeApp app(config);
        FAIL() << "expected a FatalError";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid MeleeConfig: swing_sound"), std::string::npos)
            << error.what();
    }
}

TEST(Melee, ASwingLandsAtItsHitTimeAndNotBefore) {
    MeleeApp app;
    app.with_hit_time();
    app.send(at_rat);
    app.ok("assert.melee_swings ada 1");
    app.ok("assert.melee_landed ada 0");
    EXPECT_EQ(app.world().get<const gameplay_api::Vitals>(app.ada).stamina(), 25U);
    EXPECT_EQ(app.world().get<const gameplay_api::ShownActions>(app.ada).attacks, 1U);
    for (int index = 0; index < 12; ++index) {
        app.tick();
        EXPECT_TRUE(app.hits().empty()) << "no hit before the hit time";
    }
    app.tick();
    ASSERT_EQ(app.hits().size(), 1U) << "the hit, 13 ticks after the start";
    EXPECT_EQ(app.hits()[0].second, 4U);
    app.ok("assert.melee_landed ada 1");
}

TEST(Melee, ASwingWhoseSwingerDiesBeforeTheHitTimeNeverLands) {
    MeleeApp app;
    app.with_hit_time();
    app.send(at_rat);
    app.tick(5);
    auto health = app.world().get<const gameplay_api::Health>(app.ada);
    health.apply_damage(100);
    app.world().add<gameplay_api::Health>(app.ada, health);
    app.tick(30);
    EXPECT_TRUE(app.hits().empty());
    app.ok("assert.melee_landed ada 0");
    EXPECT_EQ(app.world().get<const gameplay_api::Vitals>(app.ada).stamina(), 25U);
}

TEST(Melee, ASwingLandsFromWhereTheSwingerStandsAtTheHitTime) {
    MeleeApp app;
    app.with_hit_time();
    app.send(at_rat);
    app.world().add<api::Transform>(app.ada, api::Transform{.translation = {0.0F, 1.0F, 3.0F}});
    app.tick(20);
    EXPECT_TRUE(app.hits().empty());
    app.ok("assert.melee_landed ada 1");
}

TEST(Melee, ASwingerHitBeforeTheHitTimeLosesTheSwing) {
    MeleeApp app;
    app.with_hit_time();
    app.send(at_rat);
    app.tick();
    gameplay_api::write_message(app.world(), gameplay_api::HitApplied{.target = app.ada, .amount = 1, .remaining = 99});
    app.tick(64);
    EXPECT_TRUE(app.hits().empty());
    app.ok("assert.melee_landed ada 0");
}

constexpr std::uint32_t opening_windup = 13;
constexpr std::uint32_t chained_windup = 5;
constexpr std::uint32_t short_recovery = 26;
constexpr std::uint32_t long_recovery = 52;

// Bare hands chain 4 steps, with the hit at a third of their 0.6 s (13 ticks).
class ComboApp : public MeleeApp {
public:
    static MeleeConfig combo_config() {
        MeleeConfig config;
        config.combo.bare_hands_steps = 4;
        return config;
    }
    ComboApp() : MeleeApp(combo_config()) {
        with_hit_time();
        world().add<gameplay_api::Vitals>(ada, gameplay_api::Vitals::full(100, 0));
        world().add<gameplay_api::Health>(rat, gameplay_api::Health::full(1000));
    }
    void not_ready() {
        const std::string error = error_of("assert.melee_ready ada");
        EXPECT_NE(error.find("chain window"), std::string::npos) << error;
    }
};

TEST(MeleeCombo, FourChainedSwingsHit4446AndTheLastRecoversLong) {
    ComboApp app;
    app.send(at_rat);
    app.ok("assert.melee_step ada 1");
    app.tick(opening_windup - 1 + short_recovery);
    for (int step = 2; step <= 4; ++step) {
        app.ok("assert.melee_ready ada");
        app.send(at_rat);
        app.ok("assert.melee_step ada " + std::to_string(step));
        EXPECT_EQ(app.world().get<const gameplay_api::AttackSlow>(app.ada).speed_percent, 0U) << step;
        app.tick(chained_windup - 1 + short_recovery);
    }
    app.ok("assert.melee_swings ada 4");
    app.ok("assert.melee_landed ada 4");
    ASSERT_EQ(app.hits().size(), 4U);
    EXPECT_EQ(app.hits()[0].second, 4U);
    EXPECT_EQ(app.hits()[1].second, 4U);
    EXPECT_EQ(app.hits()[2].second, 4U);
    EXPECT_EQ(app.hits()[3].second, 6U) << "the finisher deals 150%";
    EXPECT_EQ(app.world().get<const gameplay_api::ShownActions>(app.ada).attack_step, 3U);
    app.ok("assert.melee_step ada 4");
    app.send(at_rat);
    app.ok("assert.melee_swings ada 4");
    app.tick(long_recovery - short_recovery);
    app.ok("assert.melee_step ada none");
    app.send(at_rat);
    app.ok("assert.melee_step ada 1");
}

TEST(MeleeCombo, AChainedSwingHitsAfterTheShortWindUp) {
    ComboApp app;
    app.send(at_rat);
    app.tick(opening_windup - 1 + short_recovery);
    const std::size_t before = app.hits().size();
    app.send(at_rat);
    app.tick(chained_windup - 1);
    EXPECT_EQ(app.hits().size(), before) << "not one tick early";
    app.tick();
    EXPECT_EQ(app.hits().size(), before + 1) << "the chained hit";
}

TEST(MeleeCombo, ASwingBeforeTheChainPointIsRefusedAndOneAfterTheWindowToo) {
    ComboApp app;
    app.ok("assert.melee_ready ada");
    app.send(at_rat);
    app.tick(opening_windup - 1 + short_recovery - 2);
    app.not_ready();
    app.send(at_rat);
    app.ok("assert.melee_swings ada 1");
    app.tick(2 + 13 + 1);
    app.not_ready();
    app.send(at_rat);
    app.ok("assert.melee_swings ada 1");
    app.ok("assert.melee_step ada 1");
    app.tick(long_recovery);
    app.ok("assert.melee_step ada none");
    app.ok("assert.melee_ready ada");
    app.send(at_rat);
    app.ok("assert.melee_step ada 1");
}

TEST(MeleeCombo, DamageEndsTheComboAndFreesTheSwinger) {
    ComboApp app;
    app.send(at_rat);
    app.tick(opening_windup + 2);
    gameplay_api::write_message(app.world(), gameplay_api::HitApplied{.target = app.ada, .amount = 1, .remaining = 99});
    app.tick();
    app.ok("assert.melee_step ada none");
    EXPECT_FALSE(app.world().has<gameplay_api::AttackSlow>(app.ada));
}

TEST(MeleeCombo, RaisingTheGuardEndsTheCombo) {
    ComboApp app;
    app.equip("shield", EquipSlot::OffHand);
    app.send(at_rat);
    app.send("melee.guard 1");
    app.ok("assert.melee_step ada none");
    EXPECT_FALSE(app.world().has<gameplay_api::AttackSlow>(app.ada));
}

TEST(Melee, AHitStunRefusesSwingsAndTheGuardAndDropsARaisedGuard) {
    MeleeApp app;
    app.equip("shield", EquipSlot::OffHand);
    app.send("melee.guard 1");
    app.ok("assert.guard ada up");
    app.world().add<gameplay_api::HitStun>(app.ada, gameplay_api::HitStun{.ticks_left = 20});
    app.tick();
    app.ok("assert.guard ada down");
    app.send("melee.guard 1");
    app.ok("assert.guard ada down");
    app.send(at_rat);
    app.ok("assert.melee_swings ada 0");
    EXPECT_TRUE(app.hits().empty());
    EXPECT_NE(app.error_of("assert.melee_ready ada").find("reels from a hit"), std::string::npos);
    app.world().add<gameplay_api::HitStun>(app.ada, gameplay_api::HitStun{.ticks_left = 0});
    app.ok("assert.melee_ready ada");
    app.send(at_rat);
    app.ok("assert.melee_swings ada 1");
}

}  // namespace
}  // namespace retreat::modules_melee
