// The HUD with only the engine API and the contract. Replaces every test of
// crates/retreat_module_combat_hud/tests/combat_hud/main.rs: a_living_armed_player_sees_crosshair_ammo_and_health,
// the_dead_see_the_countdown_instead_of_the_weapon, every_carried_weapon_is_listed_with_its_ammo,
// each_element_needs_its_module, the_widgets_follow_the_local_player_and_the_hit_marker_ends,
// a_running_match_shows_its_clock_and_the_scoreboard_only_when_asked,
// a_finished_match_shows_the_winner_the_scores_and_the_countdown, the_scoreboard_clears_the_middle_of_the_screen,
// the_kill_feed_shows_new_deaths_for_a_while_and_skips_old_ones,
// the_match_widgets_follow_the_match_and_the_scoreboard_switch,
// a_kill_is_in_the_killers_color_and_dark_colors_are_lightened,
// the_reserve_and_carried_items_show_only_what_the_player_has,
// what_was_picked_up_is_named_in_catalog_order_unless_dead_or_covered.
#include <gtest/gtest.h>

#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_combat_hud/config.hpp"
#include "retreat_module_combat_hud/match_view.hpp"
#include "retreat_module_combat_hud/module.hpp"
#include "retreat_module_combat_hud/view.hpp"
#include "retreat_module_combat_hud/widgets.hpp"

namespace retreat::modules_combat_hud {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::WeaponKind;
using gameplay_api::WeaponStatus;
using Ammo = std::vector<std::pair<WeaponKind, std::string>>;
using Lines = std::vector<std::string>;

WeaponStatus weapon(std::uint32_t ammo, WeaponKind kind = WeaponKind::Rifle, std::uint32_t magazine = 30) {
    return WeaponStatus{.kind = kind, .ammo = ammo, .magazine = magazine};
}

gameplay_api::Weapons carrying(std::initializer_list<WeaponStatus> list) {
    gameplay_api::Weapons weapons;
    for (const WeaponStatus& status : list) {
        weapons.put(status);
    }
    return weapons;
}

HudInput input() {
    HudInput made;
    made.health = gameplay_api::Health::full(100);
    made.weapons = carrying({weapon(12)});
    return made;
}

TEST(CombatHud, ALivingArmedPlayerSeesCrosshairAmmoAndHealth) {
    const HudView view = hud_view(input());
    EXPECT_TRUE(view.crosshair);
    EXPECT_FALSE(view.hit);
    EXPECT_FALSE(view.respawn.has_value());
    EXPECT_EQ(view.ammo, (Ammo{{WeaponKind::Rifle, "Rifle 12/30"}}));
    EXPECT_EQ(view.health, std::optional<std::string>("Health 100"));
    HudInput reloading = input();
    WeaponStatus status = weapon(0);
    status.reload_ticks_left = 5;
    reloading.weapons = carrying({status});
    EXPECT_EQ(hud_view(reloading).ammo, (Ammo{{WeaponKind::Rifle, "Rifle reloading"}}));
}

TEST(CombatHud, TheDeadSeeTheCountdownInsteadOfTheWeapon) {
    gameplay_api::Health health = gameplay_api::Health::full(100);
    health.apply_damage(100);
    const auto seconds = [&health](std::uint32_t ticks_left) {
        HudInput dead = input();
        dead.health = health;
        dead.respawn = gameplay_api::RespawnTimer{.ticks_left = ticks_left};
        return hud_view(dead);
    };
    const HudView view = seconds(192);
    EXPECT_FALSE(view.crosshair);
    EXPECT_TRUE(view.ammo.empty());
    EXPECT_EQ(view.respawn, std::optional<std::string>("Respawn in 3"));
    EXPECT_EQ(seconds(129).respawn, std::optional<std::string>("Respawn in 3"));
    EXPECT_EQ(seconds(1).respawn, std::optional<std::string>("Respawn in 1"));
}

TEST(CombatHud, EveryCarriedWeaponIsListedWithItsAmmo) {
    const WeaponStatus rockets = weapon(3, WeaponKind::Launcher, 4);
    HudInput both = input();
    both.weapons = carrying({rockets, weapon(12)});
    EXPECT_EQ(hud_view(both).ammo, (Ammo{{WeaponKind::Rifle, "Rifle 12/30"}, {WeaponKind::Launcher, "Rockets 3/4"}}));
    HudInput only = input();
    only.weapons = carrying({rockets});
    EXPECT_EQ(hud_view(only).ammo, (Ammo{{WeaponKind::Launcher, "Rockets 3/4"}}));
    HudInput none = input();
    none.weapons = gameplay_api::Weapons{};
    EXPECT_FALSE(hud_view(none).crosshair);
    EXPECT_TRUE(hud_view(none).ammo.empty());
}

TEST(CombatHud, EachElementNeedsItsModule) {
    HudInput unarmed = input();
    unarmed.weapons.reset();
    unarmed.hit = true;
    const HudView view = hud_view(unarmed);
    EXPECT_FALSE(view.crosshair);
    EXPECT_FALSE(view.hit);
    EXPECT_TRUE(view.ammo.empty());
    EXPECT_TRUE(view.health.has_value());
    HudInput no_health = input();
    no_health.health.reset();
    EXPECT_TRUE(hud_view(no_health).crosshair);
    EXPECT_FALSE(hud_view(no_health).health.has_value());
    EXPECT_EQ(hud_view(HudInput{}), HudView{});
}

struct Game {
    api::App app;

    Game() {
        install_combat_hud(app);
        EXPECT_TRUE(app.finish().has_value());
    }
    [[nodiscard]] api::World& world() {
        return app.world();
    }
    void ok(const std::string& line) {
        const auto result = api::run_command_line(world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? std::string() : result.error().message);
    }
    void update() {
        app.run_schedule(api::Schedule::Update);
    }
    void frame() {
        app.run_fixed_tick();
        update();
    }
    void shown(std::string_view id, bool expected) {
        ok("assert.hud_shown " + std::string(id) + (expected ? " true" : " false"));
    }
    api::Entity named(const std::string& name) {
        const auto entity = world().spawn_named(name);
        EXPECT_TRUE(entity.has_value());
        return entity.value_or(api::Entity{});
    }
};

TEST(CombatHud, TheWidgetsFollowTheLocalPlayerAndTheHitMarkerEnds) {
    Game game;
    const api::Entity player = game.named("player_0");
    game.world().add<PlayerId>(player, PlayerId{.value = 0});
    game.world().add<gameplay_api::Health>(player, gameplay_api::Health::full(100));
    game.world().add<gameplay_api::Weapons>(player, carrying({weapon(30)}));
    game.frame();
    game.shown(health_widget, false);
    game.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    game.frame();
    game.shown(health_widget, true);
    game.shown(crosshair_widget, true);
    game.shown(ammo_widget(WeaponKind::Rifle), true);
    game.shown(ammo_widget(WeaponKind::Launcher), false);
    game.shown(hit_widget, false);
    const auto hit = [&](std::uint32_t hits) {
        game.world().get<gameplay_api::Weapons>(player).of_mut(WeaponKind::Rifle)->hits_landed = hits;
    };
    hit(1);
    game.frame();
    game.shown(hit_widget, true);
    for (int frame = 0; frame < 20; ++frame) {
        game.frame();
    }
    game.shown(hit_widget, false);
    // A slow frame runs more ticks than the marker lasts: it is still drawn once.
    hit(2);
    for (int tick = 0; tick < 40; ++tick) {
        game.app.run_fixed_tick();
    }
    game.update();
    game.shown(hit_widget, true);
    game.frame();
    game.shown(hit_widget, false);
}

gameplay_api::PlayerRoster names() {
    return gameplay_api::PlayerRoster{
        .entries = {{.name = "Red", .color = {0.9F, 0.1F, 0.1F}}, {.name = "Blue", .color = {0.1F, 0.3F, 0.9F}}}};
}

gameplay_api::Scoreboard board() {
    gameplay_api::Scoreboard made;
    made.entry_mut({.value = 0}).deaths = 2;
    auto& blue = made.entry_mut({.value = 1});
    blue.points = 2;
    blue.kills = 2;
    return made;
}

MatchInput match_input(gameplay_api::MatchPhase phase) {
    return MatchInput{.state = gameplay_api::MatchState{.phase = phase},
                      .board = board(),
                      .own = PlayerId{.value = 0},
                      .scoreboard_wanted = false};
}

std::string words(const std::string& line) {
    std::string joined;
    bool gap = false;
    for (const char letter : line) {
        if (letter == ' ') {
            gap = !joined.empty();
            continue;
        }
        joined += gap ? " " : "";
        gap = false;
        joined += letter;
    }
    return joined;
}

TEST(CombatHud, ARunningMatchShowsItsClockAndTheScoreboardOnlyWhenAsked) {
    MatchInput running = match_input(gameplay_api::MatchPhase::running(64 * 125 - 1));
    const MatchView view = match_view(running, names());
    EXPECT_EQ(view.clock, std::optional<std::string>("2:05"));
    EXPECT_FALSE(view.result.has_value());
    EXPECT_FALSE(view.score_head.has_value());
    EXPECT_TRUE(view.score_rows.empty());
    running.scoreboard_wanted = true;
    const MatchView asked = match_view(running, names());
    const std::string head = asked.score_head.value_or("");
    EXPECT_EQ(words(head), "Player Pts K D");
    ASSERT_EQ(asked.score_rows.size(), 2U);
    EXPECT_EQ(words(asked.score_rows[0].text), "Blue 2 2 0");
    EXPECT_EQ(words(asked.score_rows[1].text), "> Red 0 0 2");
    EXPECT_EQ(asked.score_rows[0].text.size(), head.size());
    EXPECT_EQ(asked.score_rows[1].text.size(), head.size());
}

TEST(CombatHud, AFinishedMatchShowsTheWinnerTheScoresAndTheCountdown) {
    const MatchView view =
        match_view(match_input(gameplay_api::MatchPhase::finished(PlayerId{.value = 1}, 65)), names());
    EXPECT_EQ(view.result, std::optional(PlayerLine{.player = PlayerId{.value = 1}, .text = "Blue wins"}));
    EXPECT_EQ(view.clock, std::optional<std::string>("Next match in 2"));
    EXPECT_EQ(view.score_rows.size(), 2U);
    const MatchView draw = match_view(match_input(gameplay_api::MatchPhase::finished(std::nullopt, 1)), names());
    EXPECT_EQ(draw.result, std::optional(PlayerLine{.player = std::nullopt, .text = "Draw"}));
    EXPECT_EQ(match_view(MatchInput{}, names()), MatchView{});
}

TEST(CombatHud, TheScoreboardClearsTheMiddleOfTheScreen) {
    gameplay_api::Health health = gameplay_api::Health::full(100);
    health.apply_damage(100);
    HudInput covered = input();
    covered.health = health;
    covered.respawn = gameplay_api::RespawnTimer{.ticks_left = 10};
    covered.hit = true;
    covered.covered = true;
    const HudView view = hud_view(covered);
    EXPECT_FALSE(view.crosshair);
    EXPECT_FALSE(view.hit);
    EXPECT_FALSE(view.respawn.has_value());
    EXPECT_TRUE(view.health.has_value());
}

TEST(CombatHud, TheKillFeedShowsNewDeathsForAWhileAndSkipsOldOnes) {
    gameplay_api::KillLog log;
    log.push({.value = 0}, PlayerId{.value = 1});
    KillFeed feed;
    // Joining late: what happened before is not news.
    feed.tick(&log, 3);
    EXPECT_TRUE(feed.latest(4).empty());
    log.push({.value = 1}, PlayerId{.value = 1});
    log.push({.value = 0}, std::nullopt);
    feed.tick(&log, 3);
    const auto lines = [&feed](std::size_t most) {
        Lines texts;
        for (const auto& entry : feed.latest(most)) {
            texts.push_back(kill_line(entry, names()).text);
        }
        return texts;
    };
    EXPECT_EQ(lines(4), (Lines{"Blue blew up", "Red fell"}));
    EXPECT_EQ(lines(1), (Lines{"Red fell"}));
    feed.tick(&log, 3);
    feed.tick(&log, 3);
    EXPECT_EQ(lines(4).size(), 2U);
    feed.tick(&log, 3);
    EXPECT_TRUE(lines(4).empty());
    log.push({.value = 0}, PlayerId{.value = 1});
    feed.tick(&log, 3);
    EXPECT_EQ(lines(4), (Lines{"Blue killed Red"}));
    feed.tick(nullptr, 3);
    EXPECT_TRUE(lines(4).empty());
}

TEST(CombatHud, TheMatchWidgetsFollowTheMatchAndTheScoreboardSwitch) {
    Game game;
    game.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    const api::Entity match = game.named("match");
    game.world().add<gameplay_api::MatchState>(
        match, gameplay_api::MatchState{.phase = gameplay_api::MatchPhase::running(640)});
    game.world().add<gameplay_api::Scoreboard>(match, board());
    game.world().add<gameplay_api::KillLog>(match);
    game.update();
    game.ok("assert.hud_text hud_match_clock 0:10");
    game.ok("assert.hud_shown hud_match_score_head false");
    game.ok("hud.scoreboard on");
    game.update();
    game.ok("assert.hud_text hud_match_score_row0 Blue 2 2 0");
    game.ok("assert.hud_text hud_match_score_row1 > Red 0 0 2");
    // A row is in its player's color on the panel the others share.
    const std::optional<api::SrgbColor> panel = CombatHudConfig{}.panel;
    const auto& hud = game.world().resource<api::UiHud>();
    const auto style = [&hud](std::string_view id) {
        const api::HudState* state = hud.widget(id);
        EXPECT_NE(state, nullptr) << id;
        return state != nullptr ? state->style : api::HudStyle{};
    };
    const api::SrgbColor blue = readable(gameplay_api::PlayerRoster{}.color({.value = 1}));
    EXPECT_EQ(style("hud_match_score_row0").color, blue);
    EXPECT_EQ(style("hud_match_score_row0").panel, panel);
    EXPECT_EQ(style("hud_match_score_head").panel, panel);
    EXPECT_EQ(style(clock_widget).color, api::SrgbColor::white());
    game.ok("assert.hud_shown hud_match_score_row2 false");
    game.ok("hud.scoreboard off");
    game.update();
    game.ok("assert.hud_shown hud_match_score_row0 false");
}

TEST(CombatHud, AKillIsInTheKillersColorAndDarkColorsAreLightened) {
    gameplay_api::KillEntry entry{.number = 0, .victim = {.value = 0}, .killer = PlayerId{.value = 1}};
    EXPECT_EQ(kill_line(entry, names()).player, std::optional(PlayerId{.value = 1}));
    entry.killer.reset();
    EXPECT_EQ(kill_line(entry, names()).player, std::optional(PlayerId{.value = 0}));
    const api::SrgbColor light = readable({0.0F, 0.0F, 1.0F});
    EXPECT_GT(light.r, 0.3F);
    EXPECT_GT(light.g, 0.3F);
    EXPECT_EQ(light.b, 1.0F);
}

gameplay_api::ItemDefinition item(const std::string& id, const std::string& name, gameplay_api::ItemKind kind,
                                  std::uint32_t max_count) {
    return {.id = {.value = id}, .name = name, .kind = kind, .max_count = max_count};
}

TEST(CombatHud, TheReserveAndCarriedItemsShowOnlyWhatThePlayerHas) {
    const auto rounds = item("rounds", "Rounds", gameplay_api::ItemKind::ammo(WeaponKind::Rifle), 90);
    const auto kit = item("kit", "Health kit", gameplay_api::ItemKind::heal(50), 3);
    const auto launcher =
        item("launcher", "Rocket launcher", gameplay_api::ItemKind::weapon_of(WeaponKind::Launcher), 1);
    gameplay_api::Inventory inventory(4);
    inventory.add(rounds, 45);
    HudInput without = input();
    without.weapons = carrying({weapon(12), weapon(4, WeaponKind::Launcher)});
    without.inventory = inventory;
    without.catalog = {.items = {rounds, kit, launcher}};
    const HudView view = hud_view(without);
    EXPECT_EQ(view.ammo, (Ammo{{WeaponKind::Rifle, "Rifle 12/30 +45"}}));
    EXPECT_TRUE(view.items.empty());
    inventory.add(kit, 2);
    without.inventory = inventory;
    EXPECT_EQ(hud_view(without).items, (Lines{"Health kit x2"}));
}

TEST(CombatHud, WhatWasPickedUpIsNamedInCatalogOrderUnlessDeadOrCovered) {
    HudInput made = input();
    made.catalog = {.items = {item("rounds", "Rounds", gameplay_api::ItemKind::ammo(WeaponKind::Rifle), 90),
                              item("kit", "Health kit", gameplay_api::ItemKind::heal(50), 3)}};
    made.taken = {{.item = {.value = "kit"}, .count = 1},
                  {.item = {.value = "rounds"}, .count = 30},
                  {.item = {.value = "rounds"}, .count = 5}};
    EXPECT_EQ(hud_view(made).pickups, (Lines{"+35 Rounds", "+1 Health kit"}));
    made.covered = true;
    EXPECT_TRUE(hud_view(made).pickups.empty());
}

}  // namespace
}  // namespace retreat::modules_combat_hud
