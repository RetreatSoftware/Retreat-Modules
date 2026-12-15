// Entry portals with only the contract: the maximum entry level, the dungeon's fixed entrance where everyone arrives,
// the announced arrival, the short way out, the protection that attacking ends, sounds and the channel.
//
// Replaces the Rust tests (tests/entry_portals/main.rs):
// - everyone_arrives_at_the_dungeons_fixed_entrance_and_the_dungeon_is_told
// - the_entrance_lets_the_arrival_out_only_right_after_arriving
// - a_character_above_the_maximum_entry_level_is_refused_and_underleveled_entry_is_free
// - away_from_a_portal_nothing_happens_but_a_notice
// - protection_lasts_its_time_and_ends_at_once_on_an_attack
// - an_arrival_announcement_is_gone_after_its_time
// - entering_and_leaving_are_heard_once_each_where_the_character_arrives
// - trips_are_silent_by_default
// - a_too_loud_portal_names_its_field
// - the_trip_happens_only_when_the_channel_completes
// - moving_a_hit_an_attack_or_death_cancel_the_channel_with_no_trip
// - a_blocked_hit_does_not_cancel_and_pressing_again_does
// - the_interact_key_enters_in_a_city_portal_and_leaves_in_the_entrance
// - a_leave_channel_started_in_time_completes_after_the_way_out_closed
// - zero_seconds_is_an_instant_trip
// - an_open_gate_is_entered_like_a_city_portal_and_its_level_limit_applies
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <string>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::modules_entry_portals {
namespace {

using namespace testing;
using gameplay_api::ChannelAction;

constexpr Vec3 at_gate{0.0F, 0.0F, -25.0F};

[[nodiscard]] float distance(Vec3 a, Vec3 b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

TEST(EntryPortals, EveryoneArrivesAtTheDungeonsFixedEntranceAndTheDungeonIsTold) {
    PortalApp game;
    game.tick();
    game.ok("assert.entrance_portals 1");
    const auto body = game.ada({0.5F, 0.0F, -25.0F}, 3);
    game.enter();
    const auto feet = game.sent_to(body);
    ASSERT_TRUE(feet.has_value());
    EXPECT_LT(distance(*feet, entrance), 1.0e-3F);
    EXPECT_EQ(game.area_of(body), "dungeon");
    EXPECT_EQ(game.app.world().get<gameplay_api::LookAngles>(body).yaw, 1.0F);
    EXPECT_TRUE(game.app.world().has<gameplay_api::Protection>(body));
    game.ok("assert.way_out ada yes");
    const auto told = game.announcements();
    ASSERT_EQ(told.size(), 1U);
    EXPECT_LT(distance(told[0].first, entrance), 1.0e-3F);
    EXPECT_EQ(told[0].second, std::string(arrival_text));
    EXPECT_LE(api::ui_text_width(std::string(arrival_text), 18.0F), api::hud_text_width);
    // A second arrival: the same entrance, a second announcement; still one entrance portal.
    game.stand_at_arrival(body);
    game.put(body, at_gate);
    game.enter();
    const auto again = game.sent_to(body);
    ASSERT_TRUE(again.has_value());
    EXPECT_LT(distance(*again, entrance), 1.0e-3F);
    EXPECT_EQ(game.announcements().size(), 2U);
    game.tick();
    game.ok("assert.entrance_portals 1");
}

TEST(EntryPortals, TheEntranceLetsTheArrivalOutOnlyRightAfterArriving) {
    PortalApp game;
    const auto body = game.ada(at_gate, 1);
    game.enter();
    game.stand_at_arrival(body);
    game.leave();
    const auto home = game.sent_to(body);
    ASSERT_TRUE(home.has_value());
    EXPECT_LT(distance(*home, {0.0F, 0.0F, 8.0F}), 1.0e-3F);
    EXPECT_EQ(game.area_of(body), "city");
    game.ok("assert.way_out ada no");
    // Again, and wait past the 5 s: the way out is closed.
    game.put(body, at_gate);
    game.app.world().remove<api::PhysicsTeleport>(body);
    game.enter();
    game.stand_at_arrival(body);
    game.ticks(319);
    game.ok("assert.way_out ada yes");
    game.tick();
    game.ok("assert.way_out ada no");
    game.ok("portal.leave");
    EXPECT_FALSE(game.sent_to(body).has_value());
    game.ok("assert.portal_notice The way out is closed");
    // In time but away from the entrance: nothing either.
    game.put(body, at_gate);
    game.enter();
    game.put(body, {515.0F, 0.0F, 0.0F});
    game.app.world().remove<api::PhysicsTeleport>(body);
    game.ok("portal.leave");
    EXPECT_FALSE(game.sent_to(body).has_value());
    game.ok("assert.portal_notice Stand in the entrance to leave");
}

TEST(EntryPortals, ACharacterAboveTheMaximumEntryLevelIsRefusedAndUnderleveledEntryIsFree) {
    PortalApp game;
    const auto body = game.ada(at_gate, 10);
    game.ok("portal.enter");
    EXPECT_FALSE(game.sent_to(body).has_value());
    game.ok("assert.portal_notice Level 10 is too high (at most 9)");
    EXPECT_TRUE(game.announcements().empty());
    game.app.world().add<gameplay_api::CharacterLevel>(body, gameplay_api::CharacterLevel{.value = 1});
    game.enter();
    EXPECT_TRUE(game.sent_to(body).has_value());
    game.ok("assert.portal_notice");
    EXPECT_TRUE(may_enter(9, 9U));
    EXPECT_FALSE(may_enter(10, 9U));
    EXPECT_TRUE(may_enter(60, std::nullopt));
}

TEST(EntryPortals, AwayFromAPortalNothingHappensButANotice) {
    PortalApp game;
    const auto body = game.ada({0.0F, 0.0F, 0.0F}, 1);
    game.ok("portal.enter");
    EXPECT_FALSE(game.sent_to(body).has_value());
    game.ok("assert.portal_notice Stand in a portal to enter");
}

TEST(EntryPortals, ProtectionLastsItsTimeAndEndsAtOnceOnAnAttack) {
    PortalApp game;
    const auto body = game.ada(at_gate, 1);
    game.enter();
    game.ok("assert.protected ada");
    // 4 s at 64 ticks a second.
    game.ticks(255);
    game.ok("assert.protected ada");
    game.tick();
    game.ok("assert.unprotected ada");
    // Again, and this time the character attacks.
    game.put(body, at_gate);
    game.enter();
    game.tick();
    game.ok("assert.protected ada");
    gameplay_api::write_message(game.app.world(), gameplay_api::AttackStarted{.attacker = body});
    game.tick();
    game.ok("assert.unprotected ada");
}

TEST(EntryPortals, AnArrivalAnnouncementIsGoneAfterItsTime) {
    PortalApp game({.announcement_seconds = 1.0F});
    game.ada(at_gate, 1);
    game.enter();
    EXPECT_EQ(game.announcements().size(), 1U);
    game.ticks(70);
    EXPECT_TRUE(game.announcements().empty());
    game.ok("assert.entrance_portals 1");
}

// The sound ids and places asked for since the last call.
std::vector<std::pair<std::string, std::optional<Vec3>>> heard(PortalApp& game) {
    auto& events = game.app.world().resource<api::SoundEvents>();
    std::vector<std::pair<std::string, std::optional<Vec3>>> found;
    found.reserve(events.requests.size());
    for (const auto& event : events.requests) {
        found.emplace_back(event.id, event.at ? std::optional<Vec3>(event.at->position) : std::nullopt);
    }
    events.requests.clear();
    return found;
}

TEST(EntryPortals, EnteringAndLeavingAreHeardOnceEachWhereTheCharacterArrives) {
    PortalApp game({.portal_sound = gameplay_api::SoundCue{.path = "sounds/portal.wav", .volume = 0.5F}});
    const auto body = game.ada(at_gate, 1);
    game.ticks(2);
    EXPECT_TRUE(heard(game).empty());
    game.enter();
    game.tick();
    auto first = heard(game);
    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first[0].first, "portal/ada/1");
    ASSERT_TRUE(first[0].second.has_value());
    EXPECT_LT(distance(*first[0].second, entrance), 1.0e-3F);
    game.stand_at_arrival(body);
    game.ticks(10);
    EXPECT_TRUE(heard(game).empty()) << "a trip is heard once";
    game.leave();
    game.tick();
    auto second = heard(game);
    ASSERT_EQ(second.size(), 1U);
    EXPECT_EQ(second[0].first, "portal/ada/2");
    ASSERT_TRUE(second[0].second.has_value());
    EXPECT_LT(distance(*second[0].second, {0.0F, 0.0F, 8.0F}), 1.0e-3F);
}

TEST(EntryPortals, TripsAreSilentByDefault) {
    PortalApp game;
    const auto body = game.ada(at_gate, 1);
    game.tick();
    game.enter();
    game.tick();
    EXPECT_EQ(game.app.world().get<PortalTrips>(body).trips, 1U);
    EXPECT_TRUE(heard(game).empty());
}

TEST(EntryPortals, ATooLoudPortalNamesItsField) {
    api::App app;
    app.insert_resource(
        EntryPortalsConfig{.portal_sound = gameplay_api::SoundCue{.path = "sounds/portal.wav", .volume = 99.0F}});
    try {
        install_entry_portals(app);
        FAIL() << "expected a FatalError";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid EntryPortalsConfig: portal_sound"), std::string::npos)
            << error.what();
    }
}

TEST(EntryPortals, TheTripHappensOnlyWhenTheChannelCompletes) {
    PortalApp game;
    const auto body = game.ada(at_gate, 1);
    game.ok("portal.enter");
    const auto started = game.channel_of(body);
    if (!started) {
        FAIL() << "the channel did not start";
    }
    EXPECT_EQ(started->action, ChannelAction::EnterDungeon);
    EXPECT_EQ(started->total_ticks, static_cast<std::uint32_t>(channel_ticks_default));
    EXPECT_FALSE(game.sent_to(body).has_value());
    game.ticks(channel_ticks_default - 1);
    const auto almost = game.channel_of(body);
    if (!almost) {
        FAIL() << "the channel ended early";
    }
    EXPECT_GT(almost->fraction(), 0.99F);
    EXPECT_LT(almost->fraction(), 1.0F);
    EXPECT_FALSE(game.sent_to(body).has_value());
    game.tick();
    EXPECT_FALSE(game.channel_of(body).has_value());
    EXPECT_TRUE(game.sent_to(body).has_value());
}

struct Interruption {
    const char* text;
    void (*interrupt)(PortalApp&, api::Entity);
};

TEST(EntryPortals, MovingAHitAnAttackOrDeathCancelTheChannelWithNoTrip) {
    const auto cases = std::to_array<Interruption>({
        {.text = "Cancelled: you moved",
         .interrupt = [](PortalApp& game, api::Entity body) { game.put(body, {2.0F, 0.0F, -25.0F}); }},
        {.text = "Cancelled: you were hit",
         .interrupt =
             [](PortalApp& game, api::Entity body) {
                 gameplay_api::write_message(game.app.world(),
                                             gameplay_api::HitApplied{.target = body,
                                                                      .attacker = std::nullopt,
                                                                      .amount = 5,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .blocked = false,
                                                                      .remaining = 20});
             }},
        {.text = "Cancelled: you attacked",
         .interrupt =
             [](PortalApp& game, api::Entity body) {
                 gameplay_api::write_message(game.app.world(), gameplay_api::AttackStarted{.attacker = body});
             }},
        {.text = "Cancelled",
         .interrupt =
             [](PortalApp& game, api::Entity body) {
                 auto health = gameplay_api::Health::full(10);
                 health.apply_damage(10);
                 game.app.world().add<gameplay_api::Health>(body, health);
             }},
    });
    for (const auto& item : cases) {
        PortalApp game;
        const auto body = game.ada(at_gate, 1);
        game.ok("portal.enter");
        game.ticks(40);
        EXPECT_TRUE(game.channel_of(body).has_value()) << item.text << ": still going";
        item.interrupt(game, body);
        game.tick();
        EXPECT_FALSE(game.channel_of(body).has_value()) << item.text << ": cancelled";
        EXPECT_EQ(game.channel_notice(body), item.text);
        game.ticks(channel_ticks_default);
        EXPECT_FALSE(game.sent_to(body).has_value()) << item.text << ": no trip";
    }
}

TEST(EntryPortals, ABlockedHitDoesNotCancelAndPressingAgainDoes) {
    PortalApp game;
    const auto body = game.ada(at_gate, 1);
    game.ok("portal.enter");
    gameplay_api::write_message(game.app.world(), gameplay_api::HitApplied{.target = body,
                                                                           .attacker = std::nullopt,
                                                                           .amount = 0,
                                                                           .kind = gameplay_api::HitKind::Melee,
                                                                           .blocked = true,
                                                                           .remaining = 20});
    game.tick();
    EXPECT_TRUE(game.channel_of(body).has_value()) << "a blocked hit costs nothing";
    game.ok("portal.interact");
    EXPECT_FALSE(game.channel_of(body).has_value()) << "pressing again cancels";
    EXPECT_EQ(game.channel_notice(body), "Cancelled");
    game.ticks(channel_ticks_default);
    EXPECT_FALSE(game.sent_to(body).has_value());
}

TEST(EntryPortals, TheInteractKeyEntersInACityPortalAndLeavesInTheEntrance) {
    PortalApp game;
    const auto body = game.ada(at_gate, 1);
    game.channeled("portal.interact");
    const auto at = game.sent_to(body);
    ASSERT_TRUE(at.has_value());
    EXPECT_LT(distance(*at, entrance), 1.0e-3F);
    game.stand_at_arrival(body);
    game.ok("portal.interact");
    const auto channel = game.channel_of(body);
    if (!channel) {
        FAIL() << "the leave channel did not start";
    }
    EXPECT_EQ(channel->action, ChannelAction::LeaveEntrance);
    game.ticks(channel_ticks_default);
    EXPECT_EQ(game.area_of(body), "city");
}

TEST(EntryPortals, ALeaveChannelStartedInTimeCompletesAfterTheWayOutClosed) {
    PortalApp game({.way_out_seconds = 1.0F});
    const auto body = game.ada(at_gate, 1);
    game.enter();
    game.stand_at_arrival(body);
    game.ok("portal.leave");
    EXPECT_TRUE(game.channel_of(body).has_value());
    game.ticks(channel_ticks_default);
    game.ok("assert.way_out ada no");
    EXPECT_EQ(game.area_of(body), "city");
}

TEST(EntryPortals, ZeroSecondsIsAnInstantTrip) {
    PortalApp game({.enter_seconds = 0.0F});
    const auto body = game.ada(at_gate, 1);
    game.ok("portal.enter");
    EXPECT_FALSE(game.channel_of(body).has_value());
    EXPECT_TRUE(game.sent_to(body).has_value());
}

TEST(EntryPortals, AnOpenGateIsEnteredLikeACityPortalAndItsLevelLimitApplies) {
    PortalApp game;
    game.app.world().insert_resource(gameplay_api::EntryPortalSpots{});
    game.tick();
    const auto made = game.app.world().spawn_named("gate_1");
    ASSERT_TRUE(made.has_value());
    const api::Entity gate = *made;
    game.app.world().add<api::NetPose>(gate, api::NetPose{.translation = {10.0F, 0.0F, 10.0F}});
    game.app.world().add<gameplay_api::EntryGate>(
        gate, gameplay_api::EntryGate{
                  .dungeon = {"dungeon"}, .shown_rank = gameplay_api::GateRank::E, .reach = 2.0F, .cleared = false});
    const auto high = game.ada({10.5F, 0.0F, 10.0F}, 12);
    game.ok("portal.enter");
    game.ok("assert.portal_notice Level 12 is too high (at most 9)");
    game.app.world().add<gameplay_api::CharacterLevel>(high, gameplay_api::CharacterLevel{.value = 3});
    game.enter();
    const auto feet = game.sent_to(high);
    ASSERT_TRUE(feet.has_value());
    EXPECT_LT(distance(*feet, entrance), 1.0e-3F);
    // A gate that closed is no way in.
    game.stand_at_arrival(high);
    game.put(high, {10.0F, 0.0F, 10.0F});
    game.app.world().add<gameplay_api::InArea>(high, gameplay_api::InArea{.area = {"city"}});
    game.app.world().add<api::RemoveNetEntity>(gate);
    game.ok("portal.enter");
    game.ok("assert.portal_notice Stand in a portal to enter");
}

}  // namespace
}  // namespace retreat::modules_entry_portals
