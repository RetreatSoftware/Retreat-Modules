// PvP rules with only the engine API and the contract (port of tests/pvp_rules/main.rs): a player killed by a player
// reveals the killer for a while (following it), to its whole area; other deaths reveal nothing.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_interest.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_pvp_rules/module.hpp"

namespace retreat::modules_pvp_rules {
namespace {

using gameplay_api::CombatFaction;
using gameplay_api::Vec3;

class PvpApp {
public:
    explicit PvpApp(const PvpRulesConfig& config = {.reveal_seconds = 1.0F, .follow_killer = true}) {
        app.insert_resource(config);
        install_pvp_rules(app);
        EXPECT_TRUE(app.finish().has_value());
    }

    engine_api::Entity fighter(const std::string& name, CombatFaction faction, float x) {
        const auto entity = app.world().spawn_named(name);
        EXPECT_TRUE(entity.has_value());
        app.world().add<CombatFaction>(*entity, faction);
        app.world().add<engine_api::Transform>(*entity, engine_api::Transform{.translation = {x, 0.9F, 0.0F}});
        return *entity;
    }

    void move(engine_api::Entity entity, Vec3 to) {
        app.world().get<engine_api::Transform>(entity).translation = to;
    }

    void die(engine_api::Entity victim, CombatFaction faction, std::optional<engine_api::Entity> killer) {
        gameplay_api::write_message(app.world(), gameplay_api::CombatantDied{
                                                     .victim = victim, .faction = faction, .killer = killer});
        app.run_fixed_tick();
    }

    // The places of the reveal marks that are seen now; every one must be sent to the whole area.
    [[nodiscard]] std::vector<Vec3> reveals() {
        std::vector<Vec3> found;
        engine_api::World& world = app.world();
        world.for_each_named_in_name_order<const gameplay_api::MapMarker, const engine_api::NetPose>(
            [&](engine_api::Entity entity, const gameplay_api::MapMarker& marker, const engine_api::NetPose& pose) {
                if (marker.kind != gameplay_api::MarkerKind::KillReveal ||
                    world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity)) {
                    return;
                }
                EXPECT_TRUE(world.has<engine_api::NetZoneWide>(entity)) << "the whole area sees it";
                found.push_back(pose.translation);
            });
        return found;
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    engine_api::App app;
};

// Replaces `a_reveal_is_seen_in_its_tick_without_waiting_for_the_frame_to_end`.
TEST(PvpRules, ARevealIsSeenInItsTickWithoutWaitingForTheFrameToEnd) {
    PvpApp pvp;
    const auto killer = pvp.fighter("killer", CombatFaction::player(), 510.0F);
    const auto victim = pvp.fighter("victim", CombatFaction::player(), 512.0F);
    pvp.die(victim, CombatFaction::player(), killer);
    // No `Last`: a loaded server runs the next tick's script line in the same frame.
    EXPECT_EQ(pvp.error_of("assert.kill_reveals_seen 1"), "");
}

// Replaces `a_player_kill_reveals_the_killer_for_a_while_and_the_mark_follows_it`.
TEST(PvpRules, APlayerKillRevealsTheKillerForAWhileAndTheMarkFollowsIt) {
    PvpApp pvp;
    const auto killer = pvp.fighter("killer", CombatFaction::player(), 510.0F);
    const auto victim = pvp.fighter("victim", CombatFaction::player(), 512.0F);
    pvp.die(victim, CombatFaction::player(), killer);
    EXPECT_EQ(pvp.reveals(), std::vector<Vec3>({{510.0F, 0.0F, 0.0F}}));
    EXPECT_EQ(pvp.error_of("assert.kill_reveals 1"), "");
    pvp.move(killer, {520.0F, 0.9F, 4.0F});
    pvp.app.run_fixed_tick();
    EXPECT_EQ(pvp.reveals(), std::vector<Vec3>({{520.0F, 0.0F, 4.0F}}));
    pvp.app.run_schedule(engine_api::Schedule::Last);
    for (int tick = 0; tick < 70; ++tick) {
        pvp.app.run_fixed_tick();
    }
    EXPECT_TRUE(pvp.reveals().empty()) << "gone after a second";
    // Gone now, but this machine had it (scripts on loaded machines).
    pvp.app.run_schedule(engine_api::Schedule::Last);
    EXPECT_EQ(pvp.error_of("assert.kill_reveals 0"), "");
    EXPECT_EQ(pvp.error_of("assert.kill_reveals_seen 1"), "");
    EXPECT_NE(pvp.error_of("assert.kill_reveals_seen 2").find("1 different kill reveals"), std::string::npos);
}

// Replaces `a_still_mark_stays_where_the_killer_stood`.
TEST(PvpRules, AStillMarkStaysWhereTheKillerStood) {
    PvpApp pvp({.reveal_seconds = 1.0F, .follow_killer = false});
    const auto killer = pvp.fighter("killer", CombatFaction::player(), 510.0F);
    const auto victim = pvp.fighter("victim", CombatFaction::player(), 512.0F);
    pvp.die(victim, CombatFaction::player(), killer);
    pvp.move(killer, {520.0F, 0.9F, 4.0F});
    pvp.app.run_fixed_tick();
    EXPECT_EQ(pvp.reveals(), std::vector<Vec3>({{510.0F, 0.0F, 0.0F}}));
}

// Replaces `monster_kills_and_kills_of_monsters_reveal_nothing`.
TEST(PvpRules, MonsterKillsAndKillsOfMonstersRevealNothing) {
    PvpApp pvp;
    const auto player = pvp.fighter("player", CombatFaction::player(), 510.0F);
    const auto rat = pvp.fighter("rat", CombatFaction::monster(), 512.0F);
    pvp.die(player, CombatFaction::player(), rat);
    pvp.die(rat, CombatFaction::monster(), player);
    pvp.die(player, CombatFaction::player(), std::nullopt);
    EXPECT_TRUE(pvp.reveals().empty());
    EXPECT_TRUE(reveals_killer(CombatFaction::player(), CombatFaction::player()));
    EXPECT_FALSE(reveals_killer(CombatFaction::monster(), CombatFaction::player()));
}

// Not in the Rust crate: a death by one's own hand reveals nothing, and a bad config is refused naming the field.
TEST(PvpRules, ASelfKillRevealsNothingAndAnInvalidRevealTimeIsNamed) {
    PvpApp pvp;
    const auto player = pvp.fighter("player", CombatFaction::player(), 510.0F);
    pvp.die(player, CombatFaction::player(), player);
    EXPECT_TRUE(pvp.reveals().empty());
    const auto bad = PvpRulesConfig{.reveal_seconds = 0.0F, .follow_killer = true}.validate();
    ASSERT_FALSE(bad.has_value());
    EXPECT_NE(bad.error().find("reveal_seconds"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_pvp_rules
