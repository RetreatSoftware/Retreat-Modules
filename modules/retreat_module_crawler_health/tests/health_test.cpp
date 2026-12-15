// Crawler health with only the engine and the contract. Replaces crates/retreat_module_crawler_health/tests/
// crawler_health/main.rs and the unit test in src/recovery.rs, one test each:
// players_get_hit_points_from_their_stats_and_keep_what_they_miss, areas_decide_who_may_hurt_whom,
// a_raised_guard_blocks_the_front_while_it_has_the_stamina, the_last_hit_point_kills_once_and_the_test_heal_revives,
// a_player_recovers_only_a_share_of_what_it_lost_slowly, party_members_never_hurt_each_other_even_where_pvp_is_on,
// no_hit_lands_on_a_protected_arrival, a_revive_request_brings_the_dead_back_with_full_health,
// the_health_line_steps_aside_for_a_hud_that_draws_hit_points,
// a_hit_stuns_a_player_for_its_reaction_and_another_hit_starts_it_again, without_a_stun_time_nobody_is_stunned,
// only_the_share_of_the_loss_comes_back_slowly_then_it_stops.
#include <string>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_gameplay_api/stats.hpp"

namespace retreat::modules_crawler_health::testing {
namespace {

using gameplay_api::CombatFaction;
using gameplay_api::Guard;
using gameplay_api::HitStun;
using gameplay_api::Vitals;

TEST(CrawlerHealth, PlayersGetHitPointsFromTheirStatsAndKeepWhatTheyMiss) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    app.tick();
    EXPECT_EQ(app.health(ada), 100U) << "the default without stats";
    EXPECT_EQ(app.app.world().get<CombatFaction>(ada).kind, CombatFaction::Kind::Player);
    app.ok("crawler_health.hurt ada 30");
    app.tick();
    app.app.world().add<gameplay_api::CharacterStats>(ada, gameplay_api::CharacterStats{.max_health = 150});
    app.tick();
    const auto& now = app.app.world().get<gameplay_api::Health>(ada);
    EXPECT_EQ(now.current(), 120U);
    EXPECT_EQ(now.max(), 150U);
}

TEST(CrawlerHealth, AreasDecideWhoMayHurtWhom) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F, 0);
    const Entity bob = app.player("bob", 501.0F, 1);
    const Entity cid = app.player("cid", 0.0F, 2);
    const Entity rat = app.monster("rat", 502.0F);
    const Entity wolf = app.monster("wolf", 503.0F);
    app.tick();
    app.hit(rat, ada, 10, Vec3{});
    EXPECT_EQ(app.health(rat), 30U) << "a player hurts a monster";
    app.hit(ada, rat, 10, Vec3{502.0F, 1.0F, 0.0F});
    EXPECT_EQ(app.health(ada), 90U) << "a monster hurts a player";
    app.hit(bob, ada, 10, Vec3{});
    EXPECT_EQ(app.health(bob), 90U) << "PvP in the dungeon";
    app.hit(wolf, rat, 10, Vec3{});
    EXPECT_EQ(app.health(wolf), 40U) << "monsters never hurt monsters";
    app.hit(cid, rat, 10, Vec3{});
    EXPECT_EQ(app.health(cid), 100U) << "nobody is hurt in the city";
    app.hit(ada, ada, 10, Vec3{});
    EXPECT_EQ(app.health(ada), 90U) << "nobody hurts itself";
}

TEST(CrawlerHealth, ARaisedGuardBlocksTheFrontWhileItHasTheStamina) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 500.0F);
    app.app.world().add<Guard>(ada, Guard{.raised = true, .arc_degrees = 120.0F, .stamina_per_block = 10});
    app.app.world().add<Vitals>(ada, Vitals::full(15, 0));
    app.tick();
    // Yaw 0 looks along -Z: in front is negative z.
    const Vec3 front{500.0F, 1.0F, -2.0F};
    const Vec3 behind{500.0F, 1.0F, 2.0F};
    app.hit(ada, rat, 20, front);
    EXPECT_EQ(app.health(ada), 100U) << "blocked";
    EXPECT_EQ(app.app.world().get<Vitals>(ada).stamina(), 5U);
    app.hit(ada, rat, 20, behind);
    EXPECT_EQ(app.health(ada), 80U) << "from behind";
    app.hit(ada, rat, 20, front);
    EXPECT_EQ(app.health(ada), 60U) << "not enough stamina to block";
}

TEST(CrawlerHealth, TheLastHitPointKillsOnceAndTheTestHealRevives) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 501.0F);
    app.tick();
    app.hit(rat, ada, 100, Vec3{});
    app.hit(rat, ada, 100, Vec3{});
    const auto& deaths = app.app.world().resource<Deaths>().list;
    ASSERT_EQ(deaths.size(), 1U);
    EXPECT_EQ(deaths[0].first, rat);
    EXPECT_EQ(deaths[0].second, std::optional<Entity>(ada));
    app.ok("assert.crawler_dead rat");
    app.ok("crawler_health.hurt ada 500");
    app.tick();
    app.ok("assert.crawler_dead ada");
    EXPECT_TRUE(app.app.world().has<engine_api::Intangible>(ada));
    EXPECT_FALSE(app.app.world().has<engine_api::Intangible>(rat)) << "monsters are the monsters module's";
    // Still dead much later: no respawn timer.
    for (int index = 0; index < 500; ++index) {
        app.tick();
    }
    app.ok("assert.crawler_dead ada");
    app.ok("crawler_health.test_heal");
    app.ok("assert.crawler_health ada 100");
    EXPECT_FALSE(app.app.world().has<engine_api::Intangible>(ada));
    EXPECT_NE(app.error_of("assert.crawler_health ada 5"), "");
}

TEST(CrawlerHealth, APlayerRecoversOnlyAShareOfWhatItLostSlowly) {
    CrawlerApp app;
    static_cast<void>(app.player("ada", 500.0F));
    app.tick();
    app.ok("crawler_health.hurt ada 50");
    app.tick();
    app.ok("assert.crawler_health ada 50");
    app.ok("assert.crawler_health_below ada 51");
    EXPECT_NE(app.error_of("assert.crawler_health_below ada 50").find("expected fewer than 50"), std::string::npos);
    // 30% of 50 at 0.5 per second: 15 points within 30 seconds, then nothing more.
    for (int index = 0; index < 64 * 10; ++index) {
        app.tick();
    }
    app.ok("assert.crawler_health ada 55");
    for (int index = 0; index < 64 * 60; ++index) {
        app.tick();
    }
    app.ok("assert.crawler_health ada 65");
}

TEST(CrawlerHealth, OnlyTheShareOfTheLossComesBackSlowlyThenItStops) {
    gameplay_api::Health health = gameplay_api::Health::full(100);
    health.apply_damage(50);
    HealthRecovery recovery;
    recovery.after_damage(50, 30);
    EXPECT_EQ(recovery.pool_milli, 15'000U);
    std::uint32_t healed = 0;
    for (int index = 0; index < 10'000; ++index) {
        const std::uint32_t points = recovery.tick(health, 250);
        health.heal(points);
        healed += points;
    }
    EXPECT_EQ(healed, 15U);
    EXPECT_EQ(health.current(), 65U);
    EXPECT_EQ(recovery.pool_milli, 0U);
}

TEST(CrawlerHealth, PartyMembersNeverHurtEachOtherEvenWherePvpIsOn) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F, 0);
    const Entity bob = app.player("bob", 501.0F, 1);
    const Entity cid = app.player("cid", 502.0F, 2);
    app.tick();
    app.app.world().add<gameplay_api::PartyMember>(ada, gameplay_api::PartyMember{.party = 7});
    app.app.world().add<gameplay_api::PartyMember>(bob, gameplay_api::PartyMember{.party = 7});
    app.app.world().add<gameplay_api::PartyMember>(cid, gameplay_api::PartyMember{.party = 8});
    app.hit(bob, ada, 10, Vec3{});
    EXPECT_EQ(app.health(bob), 100U) << "one party";
    app.hit(cid, ada, 10, Vec3{});
    EXPECT_EQ(app.health(cid), 90U) << "another party is fair game in the dungeon";
}

TEST(CrawlerHealth, NoHitLandsOnAProtectedArrival) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.app.world().add<gameplay_api::Protection>(ada, gameplay_api::Protection{.ticks_left = 100});
    app.hit(ada, rat, 30, Vec3{502.0F, 1.0F, 0.0F});
    app.tick();
    EXPECT_EQ(app.health(ada), 100U) << "protected";
    app.app.world().remove<gameplay_api::Protection>(ada);
    app.hit(ada, rat, 30, Vec3{502.0F, 1.0F, 0.0F});
    app.tick();
    EXPECT_EQ(app.health(ada), 70U);
}

TEST(CrawlerHealth, AReviveRequestBringsTheDeadBackWithFullHealth) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.hit(ada, rat, 500, Vec3{502.0F, 1.0F, 0.0F});
    app.tick();
    EXPECT_EQ(app.health(ada), 0U);
    EXPECT_TRUE(app.app.world().has<engine_api::Intangible>(ada));
    gameplay_api::write_message(app.app.world(), gameplay_api::ReviveRequested{.target = ada});
    app.tick();
    EXPECT_EQ(app.health(ada), 100U);
    EXPECT_FALSE(app.app.world().has<engine_api::Intangible>(ada));
}

TEST(CrawlerHealth, TheHealthLineStepsAsideForAHudThatDrawsHitPoints) {
    CrawlerApp app;
    static_cast<void>(app.player("ada", 0.0F));
    app.tick();
    app.app.run_schedule(engine_api::Schedule::Update);
    const auto shown = [&app] {
        return app.app.world().resource<engine_api::UiHud>().widget(health_widget)->visible;
    };
    EXPECT_TRUE(shown());
    app.app.world().resource<gameplay_api::ReadoutsCovered>().facts.push_back(gameplay_api::ReadoutFact::Health);
    app.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(shown()) << "covered by the HUD";
}

TEST(CrawlerHealth, TheReadoutSaysDeadForTheDead) {
    CrawlerApp app;
    static_cast<void>(app.player("ada", 500.0F));
    app.tick();
    app.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_EQ(app.app.world().resource<engine_api::UiHud>().widget(health_widget)->text, "Health 100 / 100");
    app.ok("crawler_health.hurt ada 500");
    app.tick();
    app.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_EQ(app.app.world().resource<engine_api::UiHud>().widget(health_widget)->text, "Dead");
}

[[nodiscard]] std::uint32_t stun_of(CrawlerApp& app, Entity entity) {
    const auto* stun = app.app.world().try_get<const HitStun>(entity);
    return stun != nullptr ? stun->ticks_left : 0;
}

// The hit reaction (the user's rule, 2026-12-09): a hit that takes hit points stuns a player for hit_stun_seconds
// (0.5 s = 32 ticks at 64 Hz), counted down every tick; another hit starts it again in full. Monsters, blocked hits
// and the dead are never stunned.
TEST(CrawlerHealth, AHitStunsAPlayerForItsReactionAndAnotherHitStartsItAgain) {
    CrawlerApp app(CrawlerHealthConfig{.hit_stun_seconds = 0.5F});
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.hit(ada, rat, 10, Vec3{502.0F, 1.0F, 0.0F});
    EXPECT_EQ(stun_of(app, ada), 32U) << "stunned in the hit's tick";
    app.ok("assert.hit_stun ada on");
    EXPECT_NE(app.error_of("assert.hit_stun ada off"), "");
    app.tick();
    EXPECT_EQ(stun_of(app, ada), 31U);
    for (int index = 0; index < 10; ++index) {
        app.tick();
    }
    EXPECT_EQ(stun_of(app, ada), 21U);
    app.hit(ada, rat, 10, Vec3{502.0F, 1.0F, 0.0F});
    EXPECT_EQ(stun_of(app, ada), 32U) << "a new hit starts the reaction again";
    for (int index = 0; index < 40; ++index) {
        app.tick();
    }
    EXPECT_EQ(stun_of(app, ada), 0U) << "over";
    app.ok("assert.hit_stun ada off");
    EXPECT_NE(app.error_of("assert.hit_stun ada on"), "");
    EXPECT_FALSE(gameplay_api::is_stunned(app.app.world().try_get<const HitStun>(ada)));

    app.hit(rat, ada, 10, Vec3{500.0F, 1.0F, 0.0F});
    EXPECT_FALSE(app.app.world().has<HitStun>(rat)) << "monsters keep their own flinch rules";

    // A blocked hit takes nothing and does not stun.
    app.app.world().add<Guard>(ada, Guard{.raised = true, .arc_degrees = 120.0F, .stamina_per_block = 1});
    app.app.world().add<Vitals>(ada, Vitals::full(30, 0));
    app.hit(ada, rat, 10, Vec3{500.0F, 1.0F, -3.0F});
    EXPECT_EQ(stun_of(app, ada), 0U) << "blocked: no reaction";
}

TEST(CrawlerHealth, WithoutAStunTimeNobodyIsStunned) {
    CrawlerApp app;
    const Entity ada = app.player("ada", 500.0F);
    const Entity rat = app.monster("rat", 502.0F);
    app.tick();
    app.hit(ada, rat, 10, Vec3{502.0F, 1.0F, 0.0F});
    EXPECT_EQ(app.health(ada), 90U);
    EXPECT_EQ(stun_of(app, ada), 0U);
}

TEST(CrawlerHealth, ABadConfigNamesItsField) {
    const auto message = [](const CrawlerHealthConfig& config) {
        engine_api::App app;
        app.insert_resource(config);
        try {
            install_crawler_health(app);
        } catch (const engine_api::FatalError& error) {
            return std::string(error.what());
        }
        return std::string{};
    };
    EXPECT_NE(message(CrawlerHealthConfig{.base_max_health = 0}).find("base_max_health must be at least 1"),
              std::string::npos);
    EXPECT_NE(message(CrawlerHealthConfig{.recovery_per_second = -1.0F}).find("recovery_per_second"),
              std::string::npos);
    EXPECT_NE(message(CrawlerHealthConfig{.hit_stun_seconds = -1.0F}).find("hit_stun_seconds"), std::string::npos);
    EXPECT_EQ(message(CrawlerHealthConfig{}), "");
}

}  // namespace
}  // namespace retreat::modules_crawler_health::testing
