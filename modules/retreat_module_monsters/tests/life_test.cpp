// Monsters with only the contract: appearing at spots, noticing and winding up, a swing that touches, experience and a
// drop on death, and coming back after the kind's time. Replaces these Rust tests of tests/monsters/main.rs, one each:
// a_monster_appears_at_its_spot_server_driven_and_idle, it_chases_a_noticed_player_and_winds_up_and_swings_in_reach,
// a_ranged_monster_throws_its_glob_at_the_end_of_the_windup_and_it_hurts_what_it_meets,
// a_wall_stops_the_glob_and_nothing_is_hurt, a_ranged_monster_backs_away_from_a_player_that_comes_too_near,
// a_far_player_is_not_noticed, a_kills_drop_does_not_move_when_other_systems_drew_from_the_shared_rng_first,
// a_kill_gives_experience_and_a_drop_and_the_kind_comes_back, respawn_now_skips_the_wait,
// experience_is_split_by_damage_with_the_rest_to_the_top_dealer,
// a_higher_tier_makes_health_stronger_by_the_strength_per_tier,
// a_boss_death_clears_its_area_and_it_waits_for_the_reset,
// a_reset_replaces_the_living_monsters_and_removes_the_drops_of_that_area_only,
// a_closed_dungeon_holds_no_monster_until_it_opens.
#include "retreat_module_monsters/life.hpp"

#include <map>

#include "harness.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/projectile.hpp"

namespace retreat::modules_monsters::testing {
namespace {

using gameplay_api::Health;

[[nodiscard]] Vec3 velocity_of(MonstersApp& app, const std::string& name) {
    const auto* velocity = app.world().try_get<const api::PhysicsVelocitySet>(app.entity(name));
    return velocity == nullptr ? Vec3{} : velocity->value;
}

TEST(MonstersLife, AMonsterAppearsAtItsSpotServerDrivenAndIdle) {
    MonstersApp app;
    app.ticks();
    app.ok("assert.monsters 1");
    app.ok("assert.monster_alive den");
    app.ok("assert.monster_mode den idle");
    const api::Entity rat = app.entity("monster_den_1");
    EXPECT_TRUE(app.world().has<api::NetServerDriven>(rat));
    EXPECT_EQ(app.world().get<const Health>(rat).max(), 20U);
    EXPECT_EQ(app.world().get<const gameplay_api::CombatFaction>(rat), gameplay_api::CombatFaction::monster());
}

TEST(MonstersLife, ItChasesANoticedPlayerAndWindsUpAndSwingsInReach) {
    MonstersApp app;
    app.ticks();
    const api::Entity ada = app.player(505.0F);
    app.ticks();
    app.ok("assert.monster_mode den chase");
    EXPECT_GT(velocity_of(app, "monster_den_1").x, 2.9F) << "walks towards the player";
    app.move_to(ada, 501.0F);
    app.ticks();
    app.ok("assert.monster_mode den windup");
    // A quarter of a second of wind-up, then the swing lands.
    app.ticks(16);
    app.ok("assert.monster_mode den recover");
    const auto& hits = app.world().resource<Seen>().hits;
    ASSERT_EQ(hits.size(), 1U);
    EXPECT_EQ(hits[0].first, ada);
    EXPECT_EQ(hits[0].second, 6U);
}

// The same world with a second spot holding the ranged kind.
void add_spitter_spot(MonstersApp& app) {
    auto& spots = app.world().resource<gameplay_api::MonsterSpots>().spots;
    spots.push_back(
        gameplay_api::MonsterSpot{.name = "nest", .kind = "spitter", .feet = {400.0F, 0.0F, 0.0F}, .yaw = 0.0F});
    app.world().resource<gameplay_api::MapAreas>().areas[0].min = {350.0F, -50.0F};
}

TEST(MonstersLife, ARangedMonsterThrowsItsGlobAtTheEndOfTheWindupAndItHurtsWhatItMeets) {
    MonstersApp app;
    add_spitter_spot(app);
    app.ticks();
    app.ok("assert.monster_mode nest idle");
    // A player 8 m away, inside its 11 m reach: it winds up where it stands, without turning.
    const api::Entity ada = app.player(408.0F);
    app.ticks();
    app.ok("assert.monster_mode nest windup");
    app.ok("assert.monster_projectiles nest 0");
    EXPECT_EQ(velocity_of(app, "monster_nest_1"), Vec3{}) << "it stands still through the wind-up";
    // 32 ticks (0.5 s) later the glob leaves, not one tick before.
    app.ticks(31);
    app.ok("assert.monster_projectiles nest 0");
    EXPECT_TRUE(app.world().resource<Seen>().hits.empty());
    app.ticks();
    app.ok("assert.monster_release nest 32");
    app.ok("assert.monster_mode nest recover");
    const api::Entity glob = app.entity("spit_monster_nest_1_1");
    const auto& shot = app.world().get<const gameplay_api::Projectile>(glob);
    EXPECT_EQ(shot.source, gameplay_api::ProjectileSource::Monster);
    EXPECT_EQ(shot.damage, 7U);
    EXPECT_EQ(shot.shooter, "monster_nest_1");
    EXPECT_TRUE(app.world().has<api::NetPose>(glob));
    const auto& hits = app.world().resource<Seen>().hits;
    ASSERT_EQ(hits.size(), 1U) << "the glob's hit, in the tick it met the player";
    EXPECT_EQ(hits[0].first, ada);
    EXPECT_EQ(hits[0].second, 7U);
}

TEST(MonstersLife, AWallStopsTheGlobAndNothingIsHurt) {
    MonstersApp app;
    add_spitter_spot(app);
    app.ticks();
    app.player(408.0F);
    // A rock between them: every cast of the glob meets it first.
    const auto rock = app.world().spawn_named("rock");
    ASSERT_TRUE(rock.has_value());
    app.world().add<api::Transform>(*rock, api::Transform{.translation = {405.0F, 0.9F, 0.0F}});
    app.ticks(1 + 32);
    app.ok("assert.monster_release nest 32");
    const api::Entity glob = app.entity("spit_monster_nest_1_1");
    EXPECT_GT(app.world().get<const gameplay_api::Projectile>(glob).ended, 0U) << "the glob stopped at the rock";
    EXPECT_TRUE(app.world().resource<Seen>().hits.empty()) << "a rock is nothing the spider may hurt";
}

TEST(MonstersLife, ARangedMonsterBacksAwayFromAPlayerThatComesTooNear) {
    MonstersApp app;
    add_spitter_spot(app);
    app.ticks();
    const api::Entity ada = app.player(408.0F);
    app.ticks();
    app.ok("assert.monster_mode nest windup");
    app.move_to(ada, 402.0F);
    // The wind-up is never cut: it finishes, then it backs away.
    app.ticks(32 + 32 + 1);
    app.ok("assert.monster_mode nest back");
    const Vec3 velocity = velocity_of(app, "monster_nest_1");
    EXPECT_LT(velocity.x, -0.4F) << "away from the player";
    EXPECT_NEAR(std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z), 0.5F, 1e-3F)
        << "at its backing speed";
}

TEST(MonstersLife, AFarPlayerIsNotNoticed) {
    MonstersApp app;
    app.ticks();
    app.player(520.0F);
    app.ticks(5);
    app.ok("assert.monster_mode den idle");
}

// Kills the den's rat in a fresh app after `draws` numbers were drawn from the shared SimulationRng (as extraction
// portals or chests do) and returns its drop's gold.
std::uint32_t den_drop_after_shared_draws(std::uint32_t draws) {
    MonstersApp app;
    app.world().resource<gameplay_api::LootTables>().tables[0].gold = {1, 90};
    app.ticks();
    for (std::uint32_t draw = 0; draw < draws; ++draw) {
        (void)app.world().resource<api::SimulationRng>().rng.next_u64();
    }
    const api::Entity ada = app.player(520.0F);
    const api::Entity rat = app.entity("monster_den_1");
    gameplay_api::write_message(app.world(), gameplay_api::HitApplied{.target = rat,
                                                                      .attacker = ada,
                                                                      .amount = 20,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .blocked = false,
                                                                      .remaining = 0});
    app.rat_dies(ada);
    const api::Entity drop = app.entity("loot_drop_den_1");
    std::uint32_t total = 0;
    for (const auto& item : app.world().get<const gameplay_api::LootPileContents>(drop).items) {
        total += item.quantity;
    }
    return total;
}

TEST(MonstersLife, AKillsDropDoesNotMoveWhenOtherSystemsDrewFromTheSharedRngFirst) {
    // The drop's own stream (seed, spot, life): portal and chest rolls before the kill change nothing, so a slow
    // browser page and a native run get the same drop.
    const std::uint32_t quiet = den_drop_after_shared_draws(0);
    for (const std::uint32_t draws : {1U, 2U, 7U, 30U}) {
        EXPECT_EQ(den_drop_after_shared_draws(draws), quiet) << draws << " draws first";
    }
    EXPECT_GE(quiet, 1U);
    EXPECT_LE(quiet, 90U);
    // And it is the stream's own roll, not a constant: another seed's stream differs.
    auto first = api::SimulationSeed{.value = 3}.stream(drop_stream, drop_stream_key("den", 1));
    auto other = api::SimulationSeed{.value = 4}.stream("monsters.drop", "den/1");
    EXPECT_NE(first.next_u64(), other.next_u64());
}

TEST(MonstersLife, AKillGivesExperienceAndADropAndTheKindComesBack) {
    MonstersApp app;
    app.ticks();
    const api::Entity ada = app.player(520.0F);
    const api::Entity bob = app.player(521.0F, "bob", 1);
    const api::Entity rat = app.entity("monster_den_1");
    // Bob hurts it for 5 first; in the next tick Ada's 15 kill it (health judged the hits).
    const auto hit = [&](api::Entity attacker, std::uint32_t amount) {
        gameplay_api::write_message(app.world(), gameplay_api::HitApplied{.target = rat,
                                                                          .attacker = attacker,
                                                                          .amount = amount,
                                                                          .kind = gameplay_api::HitKind::Melee,
                                                                          .blocked = false,
                                                                          .remaining = 0});
    };
    hit(bob, 5);
    app.ticks();
    hit(ada, 15);
    app.rat_dies(ada);
    // 25 experience split by damage: 15 of 20 and 5 of 20, the rounding left to the top dealer.
    auto xp = app.world().resource<Seen>().xp;
    const auto by_entity = [](const auto& left, const auto& right) { return left.first.bits < right.first.bits; };
    std::ranges::sort(xp, by_entity);
    std::vector<std::pair<api::Entity, std::uint32_t>> expected{{ada, 19}, {bob, 6}};
    std::ranges::sort(expected, by_entity);
    EXPECT_EQ(xp, expected);
    app.ok("assert.monster_dead den");
    const api::Entity drop = app.entity("loot_drop_den_1");
    EXPECT_EQ(app.world().get<const gameplay_api::LootPile>(drop).items, 1U) << "5 gold";
    // Two seconds later it is back, as its second life.
    app.ticks(120);
    app.ok("assert.monster_dead den");
    app.ticks(10);
    app.ok("assert.monster_alive den");
    EXPECT_TRUE(find(app.world(), "monster_den_2").has_value());
    // An emptied drop goes.
    gameplay_api::set_loot_pile_contents(app.world(), drop, {});
    app.ticks();
    EXPECT_TRUE(app.world().has<api::RemoveNetEntity>(drop));
}

TEST(MonstersLife, RespawnNowSkipsTheWait) {
    MonstersApp app;
    app.ticks();
    app.ok("monsters.kill_all");
    // Without the health module, the test says the rat died.
    gameplay_api::write_message(app.world(),
                                gameplay_api::CombatantDied{.victim = app.entity("monster_den_1"),
                                                            .faction = gameplay_api::CombatFaction::monster(),
                                                            .killer = std::nullopt,
                                                            .position = {}});
    app.ticks();
    app.ok("assert.monsters 0");
    app.ok("monsters.respawn_now");
    app.ticks();
    app.ok("assert.monsters 1");
}

TEST(MonstersLife, ExperienceIsSplitByDamageWithTheRestToTheTopDealer) {
    using Shares = std::vector<std::pair<std::string, std::uint32_t>>;
    EXPECT_EQ(split_xp(25, {{"ada", 15}, {"bob", 5}}), (Shares{{"ada", 19}, {"bob", 6}}));
    EXPECT_EQ(split_xp(10, {{"ada", 1}, {"bob", 1}, {"cid", 1}}), (Shares{{"ada", 4}, {"bob", 3}, {"cid", 3}}));
    EXPECT_TRUE(split_xp(10, {}).empty());
}

TEST(MonstersLife, AHigherTierMakesHealthStrongerByTheStrengthPerTier) {
    EXPECT_FLOAT_EQ(tier_strength(1.5F, 0), 1.0F);
    EXPECT_FLOAT_EQ(tier_strength(1.5F, 1), 1.0F);
    EXPECT_FLOAT_EQ(tier_strength(1.5F, 3), 2.25F);
    EXPECT_EQ(scaled(20, 2.25F), 45U);
    EXPECT_EQ(scaled(1, 0.1F), 1U);
    EXPECT_EQ(scaled(0, 3.0F), 0U);
    const MonsterKind rat = rat_kind();
    MonstersApp strong({rat, spitter_kind()}, false, 3);
    strong.world().resource<MonstersConfig>().strength_per_tier = 1.5F;
    strong.ticks();
    EXPECT_EQ(strong.world().get<const Health>(strong.entity("monster_den_1")).max(), 45U);
    // The default (1 per tier) leaves every tier alike.
    MonstersApp plain({rat_kind(), spitter_kind()}, false, 6);
    plain.ticks();
    EXPECT_EQ(plain.world().get<const Health>(plain.entity("monster_den_1")).max(), 20U);
}

TEST(MonstersLife, ABossDeathClearsItsAreaAndItWaitsForTheReset) {
    MonsterKind boss = rat_kind();
    boss.boss = true;
    MonstersApp app({boss, spitter_kind()});
    app.ticks();
    app.rat_dies();
    const auto& defeats = app.world().resource<Seen>().bosses;
    ASSERT_EQ(defeats.size(), 1U);
    EXPECT_EQ(defeats[0].area, gameplay_api::AreaId{"dungeon"});
    EXPECT_EQ(defeats[0].feet, (Vec3{500.0F, 0.0F, 0.0F}));
    // Long after a rat's respawn time it is still dead.
    app.ticks(640);
    app.ok("assert.monster_dead den");
    // Not even the test command brings it back before the reset.
    app.ok("monsters.respawn_now");
    app.ticks(2);
    app.ok("assert.monster_dead den");
    gameplay_api::write_message(app.world(), gameplay_api::DungeonReset{.area = gameplay_api::AreaId{"dungeon"}});
    app.ticks(2);
    app.ok("assert.monster_alive den");
    EXPECT_TRUE(find(app.world(), "monster_den_2").has_value());
}

TEST(MonstersLife, AResetReplacesTheLivingMonstersAndRemovesTheDropsOfThatAreaOnly) {
    MonstersApp app;
    app.ticks();
    app.rat_dies();
    const api::Entity drop = app.entity("loot_drop_den_1");
    app.ticks(140);
    app.ok("assert.monster_alive den");
    const api::Entity second = app.entity("monster_den_2");
    // Another area's reset changes nothing.
    gameplay_api::write_message(app.world(), gameplay_api::DungeonReset{.area = gameplay_api::AreaId{"elsewhere"}});
    app.ticks();
    EXPECT_FALSE(app.world().has<api::RemovePhysicsBody>(second));
    gameplay_api::write_message(app.world(), gameplay_api::DungeonReset{.area = gameplay_api::AreaId{"dungeon"}});
    app.ticks();
    EXPECT_TRUE(app.world().has<api::RemovePhysicsBody>(second));
    EXPECT_TRUE(app.world().has<api::RemoveNetEntity>(drop));
    app.ticks();
    EXPECT_TRUE(find(app.world(), "monster_den_3").has_value()) << "a fresh one";
}

TEST(MonstersLife, AClosedDungeonHoldsNoMonsterUntilItOpens) {
    MonstersApp app;
    const gameplay_api::AreaId dungeon = app.world().resource<gameplay_api::MapAreas>().areas[0].id;
    app.world().resource<gameplay_api::ClosedDungeons>().areas.insert(dungeon);
    app.ticks(4);
    EXPECT_FALSE(find(app.world(), "monster_den_1").has_value()) << "no monster";
    app.ok("assert.monsters 0");
    app.world().resource<gameplay_api::ClosedDungeons>().areas.clear();
    app.ticks();
    app.ok("assert.monster_alive den");
}

}  // namespace
}  // namespace retreat::modules_monsters::testing
