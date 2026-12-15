// The crawler HUD with only the engine API and the contract libraries (port of tests/crawler_hud/main.rs): bar fills
// and lines from the character's state, parts hidden when their state is absent, the area's newest announcement.
//
// Rust tests replaced: bars_and_lines_are_pure_rules, the_hud_follows_the_character_and_hides_what_it_lacks,
// a_channel_shows_a_filling_bar_and_its_cancel_notice_for_a_few_seconds.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/readouts.hpp"
#include "retreat_module_crawler_hud/module.hpp"

namespace retreat::modules_crawler_hud {
namespace {

using engine_api::Entity;

gameplay_api::AbilityCatalog catalog() {
    const auto ability = [](const char* id, const char* name) {
        return gameplay_api::AbilityDef{.id = id,
                                        .name = name,
                                        .cooldown_seconds = 6.0F,
                                        .effect = gameplay_api::AbilityEffect::heal(1)};
    };
    return gameplay_api::AbilityCatalog{.abilities = {ability("cleave", "Cleave"), ability("war_cry", "War cry")}};
}

TEST(Lines, BarsAndLinesArePureRules) {
    EXPECT_EQ(bar_fill(30, 120), 0.25F);
    EXPECT_EQ(bar_fill(5, 0), 0.0F);
    EXPECT_EQ(bar_fill(9, 4), 1.0F);
    gameplay_api::AbilityCooldowns cooldowns;
    const std::vector<std::string> keys{"1", "2", "3", "4"};
    cooldowns.start("war_cry", 700);
    const std::vector<std::string> known{"cleave", "war_cry"};
    EXPECT_EQ(ability_line(known, cooldowns, catalog(), 1.0F / 64.0F, keys), "1 Cleave ready   2 War cry 11 s");
    EXPECT_EQ(ability_line(known, cooldowns, catalog(), 1.0F / 64.0F, std::span(keys).first(1)), "1 Cleave ready");
    EXPECT_EQ(protection_line(130, 1.0F / 64.0F), "Protected 3 s");
}

class HudApp {
public:
    HudApp() {
        engine_api::add_ui_grid_contract(app);
        app.insert_resource(catalog());
        install_crawler_hud(app);
        app.insert_resource(gameplay_api::MapAreas{.areas = {gameplay_api::Area{
                                .id = {.value = "dungeon"},
                                .name = "Dungeon",
                                .rules = {.safe = false, .pvp = true, .tier = 1, .max_entry_level = std::nullopt},
                                .min = {470.0F, -25.0F},
                                .max = {530.0F, 25.0F},
                                .home = true}}});
        app.insert_resource(gameplay_api::SoloPlayer{.player = gameplay_api::PlayerId{.value = 0}});
        EXPECT_TRUE(app.finish().has_value());
    }

    Entity body() {
        auto& world = app.world();
        const Entity entity = world.spawn_named("ada").value_or(Entity{});
        world.add<gameplay_api::PlayerId>(entity, gameplay_api::PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(
            entity, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
        world.add<engine_api::Transform>(entity, engine_api::Transform{.translation = {500.0F, 0.9F, 0.0F}});
        world.add<gameplay_api::InArea>(entity, gameplay_api::InArea{.area = {.value = "dungeon"}});
        return entity;
    }

    void frame() {
        app.run_schedule(engine_api::Schedule::Update);
    }

    [[nodiscard]] engine_api::HudState widget(std::string_view id) {
        return *app.world().resource<engine_api::UiHud>().widget(id);
    }

    engine_api::App app;
};

TEST(CrawlerHud, FollowsTheCharacterAndHidesWhatItLacks) {
    HudApp game;
    const auto covered = game.app.world().resource<gameplay_api::ReadoutsCovered>();
    for (const auto fact : {gameplay_api::ReadoutFact::Health, gameplay_api::ReadoutFact::Vitals,
                            gameplay_api::ReadoutFact::Progress, gameplay_api::ReadoutFact::Abilities}) {
        EXPECT_TRUE(covered.covers(fact)) << "the text readout steps aside";
    }
    auto health = gameplay_api::Health::full(120);
    health.apply_damage(30);
    const Entity body = game.body();
    auto& world = game.app.world();
    world.add<gameplay_api::Health>(body, health);
    world.add<gameplay_api::Vitals>(body, gameplay_api::Vitals::full(80, 0));
    world.add<gameplay_api::CharacterProgress>(
        body, gameplay_api::CharacterProgress{.level = 3, .xp = 15, .xp_to_next = 60, .class_id = std::nullopt});
    world.add<gameplay_api::Protection>(body, gameplay_api::Protection{.ticks_left = 64});
    // An older long-lived notice (an extraction portal, 90 s, 30 s gone) and a newer short one (an arrival, 20 s, just
    // made): the newer shows. One in another area never does.
    const auto announce = [&](const std::string& name, std::string text, std::uint32_t lifetime, std::uint32_t left,
                              gameplay_api::Vec3 at) {
        const Entity entity = world.spawn_named(name).value_or(Entity{});
        auto made = gameplay_api::Announcement::create(std::move(text), lifetime);
        made.ticks_left = left;
        world.add<gameplay_api::Announcement>(entity, made);
        world.add<engine_api::NetPose>(entity, engine_api::NetPose{.translation = at});
    };
    announce("a_old", "old", 5760, 3840, {480.0F, 0.0F, 0.0F});
    announce("b_new", "Someone arrived", 1280, 1280, {474.0F, 0.0F, 0.0F});
    announce("c_far", "elsewhere", 100, 100, {0.0F, 0.0F, 0.0F});
    game.frame();
    const auto health_bar = game.widget(health_widget);
    EXPECT_TRUE(health_bar.visible);
    EXPECT_EQ(health_bar.text, "90 / 120") << "numbers only on health";
    EXPECT_TRUE(game.widget(stamina_widget).text.empty());
    EXPECT_EQ(health_bar.fill, 0.75F);
    EXPECT_EQ(game.widget(stamina_widget).fill, 1.0F);
    EXPECT_FALSE(game.widget(mana_widget).visible) << "no mana pool: no bar";
    const auto xp = game.widget(xp_widget);
    EXPECT_TRUE(xp.text.empty()) << "the level is the badge's";
    EXPECT_EQ(xp.fill, 0.25F);
    EXPECT_EQ(game.widget(level_widget).text, "3");
    // One stack with its badge: the bars share one frame, the badge beside it.
    for (const auto id : {health_widget, stamina_widget, mana_widget, xp_widget}) {
        const auto kind = game.widget(id).widget.kind;
        EXPECT_EQ(kind.type, engine_api::HudKind::Type::Bar) << id;
        EXPECT_EQ(kind.stack, vitals_stack) << id << " is in the vitals stack";
    }
    EXPECT_EQ(game.widget(level_widget).widget.kind.type, engine_api::HudKind::Type::Badge);
    EXPECT_EQ(game.widget(level_widget).widget.kind.stack, vitals_stack);
    EXPECT_FALSE(game.widget(abilities_widget).visible) << "no abilities yet";
    EXPECT_EQ(game.widget(protection_widget).text, "Protected 1 s");
    EXPECT_EQ(game.widget(announcement_widget).text, "Someone arrived") << "the newest here";
    world.remove<gameplay_api::Protection>(body);
    world.add<gameplay_api::KnownAbilities>(body, gameplay_api::KnownAbilities{.abilities = {"cleave"}});
    game.frame();
    EXPECT_FALSE(game.widget(protection_widget).visible);
    EXPECT_EQ(game.widget(abilities_widget).text, "1 Cleave ready");
    // Item windows open: the bottom lines step aside, the protection and announcement stay.
    world.resource<engine_api::UiGrids>().set_view(
        "bag", engine_api::UiGridView{.title = "Bag", .columns = 2, .rows = 2, .drop_command = "bag.put"});
    game.frame();
    for (const auto id : {level_widget, health_widget, stamina_widget, xp_widget, abilities_widget}) {
        EXPECT_FALSE(game.widget(id).visible) << id << " steps aside";
    }
    EXPECT_TRUE(game.widget(announcement_widget).visible);
}

TEST(CrawlerHud, AChannelShowsAFillingBarAndItsCancelNoticeForAFewSeconds) {
    gameplay_api::Channel channel = gameplay_api::Channel::start(gameplay_api::ChannelAction::Extract, 200, {});
    EXPECT_EQ(channel_line(channel), "Extracting 0%");
    channel.ticks_left = 100;
    EXPECT_EQ(channel_line(channel), "Extracting 50%");
    channel.ticks_left = 1;
    EXPECT_EQ(channel_line(channel), "Extracting 99%");
    EXPECT_TRUE(channel_notice_visible(0.0F));
    EXPECT_TRUE(channel_notice_visible(2.9F));
    EXPECT_FALSE(channel_notice_visible(3.0F));

    HudApp game;
    const Entity body = game.body();
    game.frame();
    EXPECT_FALSE(game.widget(channel_widget).visible) << "no channel, no bar";
    game.app.world().add<gameplay_api::Channel>(
        body, gameplay_api::Channel::start(gameplay_api::ChannelAction::Extract, 200, {}));
    game.frame();
    const auto bar = game.widget(channel_widget);
    EXPECT_TRUE(bar.visible);
    EXPECT_EQ(bar.text, "Extracting 0%");
    game.app.world().remove<gameplay_api::Channel>(body);
    game.app.world().add<gameplay_api::ChannelNotice>(
        body, gameplay_api::ChannelNotice{.text = "Cancelled: you moved", .serial = 1});
    game.frame();
    EXPECT_FALSE(game.widget(channel_widget).visible);
    const auto notice = game.widget(channel_notice_widget);
    EXPECT_TRUE(notice.visible);
    EXPECT_EQ(notice.text, "Cancelled: you moved");
    EXPECT_LE(engine_api::ui_text_width("Cancelled: you were hit", 18.0F), engine_api::hud_text_width);
}

}  // namespace
}  // namespace retreat::modules_crawler_hud
