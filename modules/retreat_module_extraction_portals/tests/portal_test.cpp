// Extraction portals with only the contract: opening by chance at free spots (or never), at most so many per area, a
// lifetime, and channeling at one is a return to the city.
//
// Replaces the Rust tests (tests/extraction_portals/main.rs):
// - a_sure_chance_opens_one_portal_per_area_at_a_spot_and_it_closes_after_its_time
// - with_no_chance_there_is_never_a_portal
// - reaching_an_open_portal_returns_to_the_city_with_everything
// - the_dead_and_the_far_do_not_extract
// - announced_portals_reach_the_whole_dungeon_unless_turned_off
// - open_only_closes_the_others_and_keeps_one_already_at_the_spot
// - an_extraction_is_heard_once_where_the_character_arrives
// - extractions_are_silent_by_default
// - a_too_loud_extraction_names_its_field
// - the_extraction_happens_only_when_the_channel_completes
// - moving_a_hit_an_attack_or_the_portal_closing_cancel_it_and_pressing_again_too
// - zero_seconds_extracts_at_the_press
// - a_boss_death_opens_a_silent_portal_where_it_fell_for_its_own_time
// - a_reset_dungeon_closes_its_portals_and_no_other
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

#include "harness.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::modules_extraction_portals {
namespace {

using namespace testing;
using gameplay_api::ChannelAction;

[[nodiscard]] float distance(Vec3 a, Vec3 b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

TEST(ExtractionPortals, ASureChanceOpensOnePortalPerAreaAtASpotAndItClosesAfterItsTime) {
    auto config = quick(100);
    config.lifetime_seconds = 2.0F;
    PortalApp game(config);
    game.ticks(64);
    const auto open = game.portals();
    ASSERT_EQ(open.size(), 1U) << "at most one per area";
    EXPECT_TRUE(open[0].spot == "west" || open[0].spot == "middle" || open[0].spot == "east");
    EXPECT_TRUE(open[0].zone_wide) << "announced to the whole dungeon by default (decided with the user)";
    game.ticks(64);
    EXPECT_EQ(game.portals().size(), 1U) << "still one while it lives";
    game.ticks(80);
    // It closed after 2 s, and the next check may open another; never two at once.
    EXPECT_LE(game.portals().size(), 1U);
}

TEST(ExtractionPortals, WithNoChanceThereIsNeverAPortal) {
    PortalApp game(quick(0));
    game.ticks(640);
    EXPECT_TRUE(game.portals().empty());
}

TEST(ExtractionPortals, ReachingAnOpenPortalReturnsToTheCityWithEverything) {
    PortalApp game;
    const auto ada = game.character(499.0F);
    game.ok("extraction.open_now middle");
    game.ok("assert.extraction_portals 1");
    // Walking into the portal is no longer enough.
    game.ticks(10);
    EXPECT_FALSE(game.has_teleport(ada));
    game.extract();
    const auto* teleport = game.app.world().try_get<const api::PhysicsTeleport>(ada);
    ASSERT_NE(teleport, nullptr);
    EXPECT_LT(distance({teleport->position.x, teleport->position.y - 0.9F, teleport->position.z}, {0.0F, 0.0F, 8.0F}),
              1.0e-3F);
    EXPECT_EQ(game.area_of(ada), "city");
}

TEST(ExtractionPortals, TheDeadAndTheFarDoNotExtract) {
    PortalApp game;
    const auto far = game.character(520.0F);
    game.ok("extraction.open_now middle");
    const auto made = game.app.world().spawn_named("bob");
    ASSERT_TRUE(made.has_value());
    const api::Entity dead = *made;
    game.app.world().add<gameplay_api::PlayerId>(dead, gameplay_api::PlayerId{.value = 1});
    game.app.world().add<gameplay_api::PlayingCharacter>(
        dead, gameplay_api::PlayingCharacter{.id = {"bob-1"}, .name = "Bob", .account = {"bob"}});
    game.app.world().add<api::Transform>(dead, api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
    auto health = gameplay_api::Health::full(10);
    health.apply_damage(10);
    game.app.world().add<gameplay_api::Health>(dead, health);
    game.put(far, 520.0F);
    game.extract();
    EXPECT_FALSE(game.has_teleport(far));
    EXPECT_FALSE(game.channel_of(far).has_value()) << "no channel when far";
    game.app.world().insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 1}});
    game.extract();
    EXPECT_FALSE(game.has_teleport(dead));
    EXPECT_FALSE(game.channel_of(dead).has_value());
    EXPECT_NE(game.run("extraction.open_now nowhere").find("spots: west, middle, east"), std::string::npos);
    EXPECT_NE(game.run("extraction.open_now middle").find("already open"), std::string::npos);
}

TEST(ExtractionPortals, AnnouncedPortalsReachTheWholeDungeonUnlessTurnedOff) {
    PortalApp game;
    game.ok("extraction.open_now east");
    const auto open = game.portals();
    ASSERT_EQ(open.size(), 1U);
    EXPECT_TRUE(open[0].zone_wide);
    EXPECT_EQ(game.announcements(), 1U);
    auto quiet_config = quick(0);
    quiet_config.announced = false;
    PortalApp quiet(quiet_config);
    quiet.ok("extraction.open_now east");
    ASSERT_EQ(quiet.portals().size(), 1U);
    EXPECT_FALSE(quiet.portals()[0].zone_wide) << "found by exploring";
}

// Crawler phase 6: `extraction.open_only` leaves exactly one portal, at the spot asked for.
TEST(ExtractionPortals, OpenOnlyClosesTheOthersAndKeepsOneAlreadyAtTheSpot) {
    PortalApp game;
    game.ok("extraction.open_now west");
    game.ok("extraction.open_now east");
    game.tick();
    game.ok("extraction.open_only middle");
    game.tick();
    game.ok("assert.extraction_portals 1");
    game.ok("extraction.open_only middle");
    game.tick();
    game.ok("assert.extraction_portals 1");
    const auto error = game.run("extraction.open_only nowhere");
    EXPECT_NE(error.find("extraction.open_only"), std::string::npos) << error;
    EXPECT_NE(error.find("spots: west, middle, east"), std::string::npos) << error;
}

// Crawler phase 6: an extraction is heard once, where the character arrives in the city.
TEST(ExtractionPortals, AnExtractionIsHeardOnceWhereTheCharacterArrives) {
    auto config = quick(0);
    config.extraction_sound = gameplay_api::SoundCue{.path = "sounds/extraction.wav", .volume = 0.5F};
    PortalApp game(config);
    const auto ada = game.character(520.0F);
    game.ticks(2);
    EXPECT_TRUE(game.heard().empty());
    game.ok("extraction.open_now middle");
    game.put(ada, 500.0F);
    game.extract();
    const auto first = game.heard();
    ASSERT_EQ(first.size(), 1U);
    EXPECT_EQ(first[0].first, "extraction/ada/1");
    ASSERT_TRUE(first[0].second.has_value());
    EXPECT_LT(distance(*first[0].second, {0.0F, 0.0F, 8.0F}), 1.0e-3F);
    // In the city now: nothing repeats.
    game.app.world().add<api::Transform>(ada, api::Transform{.translation = {0.0F, 0.9F, 8.0F}});
    game.app.world().remove<api::PhysicsTeleport>(ada);
    game.ticks(10);
    EXPECT_TRUE(game.heard().empty());
}

TEST(ExtractionPortals, ExtractionsAreSilentByDefault) {
    PortalApp game;
    const auto ada = game.character(499.0F);
    game.tick();
    game.ok("extraction.open_now middle");
    game.extract();
    EXPECT_EQ(game.app.world().get<Extractions>(ada).count, 1U);
    EXPECT_TRUE(game.heard().empty());
}

TEST(ExtractionPortals, ATooLoudExtractionNamesItsField) {
    api::App app;
    auto config = quick(0);
    config.extraction_sound = gameplay_api::SoundCue{.path = "sounds/extraction.wav", .volume = 99.0F};
    app.insert_resource(config);
    try {
        install_extraction_portals(app);
        FAIL() << "expected a FatalError";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid ExtractionPortalsConfig: extraction_sound"),
                  std::string::npos)
            << error.what();
    }
}

TEST(ExtractionPortals, TheExtractionHappensOnlyWhenTheChannelCompletes) {
    PortalApp game;
    const auto ada = game.character(499.0F);
    game.ok("extraction.open_now middle");
    game.ok("extraction.use");
    const auto started = game.channel_of(ada);
    if (!started) {
        FAIL() << "the channel did not start";
    }
    EXPECT_EQ(started->action, ChannelAction::Extract);
    EXPECT_EQ(started->total_ticks, static_cast<std::uint32_t>(channel_ticks));
    game.ticks(channel_ticks - 1);
    EXPECT_FALSE(game.has_teleport(ada)) << "not yet";
    const auto going = game.channel_of(ada);
    if (!going) {
        FAIL() << "the channel ended early";
    }
    EXPECT_GT(going->fraction(), 0.99F);
    game.tick();
    EXPECT_FALSE(game.channel_of(ada).has_value());
    EXPECT_TRUE(game.has_teleport(ada)) << "sent";
}

struct Interruption {
    const char* text;
    void (*interrupt)(PortalApp&, api::Entity);
};

TEST(ExtractionPortals, MovingAHitAnAttackOrThePortalClosingCancelItAndPressingAgainToo) {
    const auto cases = std::to_array<Interruption>({
        {.text = "Cancelled: you moved",
         .interrupt = [](PortalApp& game, api::Entity body) { game.put(body, 500.5F); }},
        {.text = "Cancelled: you were hit",
         .interrupt =
             [](PortalApp& game, api::Entity body) {
                 gameplay_api::write_message(game.app.world(),
                                             gameplay_api::HitApplied{.target = body,
                                                                      .attacker = std::nullopt,
                                                                      .amount = 3,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .blocked = false,
                                                                      .remaining = 7});
             }},
        {.text = "Cancelled: you attacked",
         .interrupt =
             [](PortalApp& game, api::Entity body) {
                 gameplay_api::write_message(game.app.world(), gameplay_api::AttackStarted{.attacker = body});
             }},
        {.text = "Cancelled: the portal closed",
         .interrupt = [](PortalApp& game, api::Entity) { game.ok("extraction.open_only west"); }},
        {.text = "Cancelled", .interrupt = [](PortalApp& game, api::Entity) { game.ok("extraction.use"); }},
    });
    for (const auto& item : cases) {
        PortalApp game;
        const auto ada = game.character(499.0F);
        game.ok("extraction.open_now middle");
        game.ok("extraction.use");
        game.ticks(40);
        EXPECT_TRUE(game.channel_of(ada).has_value()) << item.text << ": going";
        item.interrupt(game, ada);
        game.tick();
        EXPECT_FALSE(game.channel_of(ada).has_value()) << item.text << ": cancelled";
        EXPECT_EQ(game.app.world().get<gameplay_api::ChannelNotice>(ada).text, item.text);
        game.ticks(channel_ticks);
        EXPECT_FALSE(game.has_teleport(ada)) << item.text << ": no trip";
    }
}

TEST(ExtractionPortals, ZeroSecondsExtractsAtThePress) {
    auto config = quick(0);
    config.channel_seconds = 0.0F;
    PortalApp game(config);
    const auto ada = game.character(499.0F);
    game.ok("extraction.open_now middle");
    game.ok("extraction.use");
    EXPECT_FALSE(game.channel_of(ada).has_value());
    EXPECT_TRUE(game.has_teleport(ada));
}

TEST(ExtractionPortals, ABossDeathOpensASilentPortalWhereItFellForItsOwnTime) {
    auto config = quick(0);
    config.boss_portal_seconds = 2.0F;
    PortalApp game(config);
    game.tick();
    const Vec3 feet{522.0F, 0.0F, 5.0F};
    gameplay_api::write_message(game.app.world(), gameplay_api::BossDefeated{.area = {"dungeon"}, .feet = feet});
    game.tick();
    const auto open = game.portals();
    ASSERT_EQ(open.size(), 1U);
    EXPECT_EQ(open[0].spot, "boss_dungeon");
    EXPECT_LT(distance(open[0].at, feet), 1.0e-3F);
    EXPECT_TRUE(open[0].zone_wide);
    EXPECT_EQ(game.announcements(), 0U) << "the clear is announced by gates, not twice";
    game.ticks(130);
    EXPECT_TRUE(game.portals().empty()) << "closed after its 2 s";
}

TEST(ExtractionPortals, AResetDungeonClosesItsPortalsAndNoOther) {
    PortalApp game;
    game.tick();
    game.ok("extraction.open_now middle");
    game.tick();
    gameplay_api::write_message(game.app.world(), gameplay_api::DungeonReset{.area = {"city"}});
    game.tick();
    EXPECT_EQ(game.portals().size(), 1U);
    gameplay_api::write_message(game.app.world(), gameplay_api::DungeonReset{.area = {"dungeon"}});
    game.tick();
    EXPECT_TRUE(game.portals().empty());
}

}  // namespace
}  // namespace retreat::modules_extraction_portals
