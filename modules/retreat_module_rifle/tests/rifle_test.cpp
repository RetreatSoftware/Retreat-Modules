// The rifle with only the engine API and the contract: casts are faked. Real shots, lag compensation and packet loss
// are checked in the game. Replaces every test of crates/retreat_module_rifle/tests/rifle/main.rs:
// a_shot_uses_a_round_and_asks_for_damage_at_the_shooters_view_tick,
// a_client_predicts_ammo_but_leaves_the_hit_to_the_server, the_fire_rate_holds_and_the_magazine_reloads_by_itself,
// the_dead_neither_shoot_nor_are_hit, a_finished_match_stops_the_shooting,
// real_damage_counts_as_a_hit_and_a_respawn_refills, reload_refills_a_part_used_magazine,
// the_held_button_fires_automatically_at_the_fire_rate,
// a_network_client_queues_its_shots_one_tick_ahead_at_the_same_rate, a_tracer_spreads_evenly_to_the_end_of_the_shot,
// a_shot_is_recorded_and_shown_with_ids_of_its_number, a_client_shows_another_players_shot_when_its_view_gets_there,
// a_shot_and_a_reload_are_each_heard_once_per_id,
// with_an_inventory_the_rifle_spends_its_reserve_and_needs_its_weapon_item.
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_rifle/config.hpp"
#include "retreat_module_rifle/module.hpp"
#include "retreat_module_rifle/state.hpp"
#include "retreat_module_rifle/tracer.hpp"

namespace retreat::modules_rifle {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

// What the faked lag-compensated cast was last asked.
struct LastShot {
    double view_tick = 0.0;
    std::size_t excluded = 0;
};

std::optional<api::Entity> character(api::World& world, std::uint32_t id) {
    const auto found = world.find_by_name(gameplay_api::player_entity_name(PlayerId{.value = id}));
    return found ? std::optional(*found) : std::nullopt;
}

// Hits the character of player 2 unless it is excluded.
std::optional<api::CastHit> hits_player_two(api::World& world, const api::RayCast& cast, double view_tick) {
    world.resource<LastShot>() = LastShot{.view_tick = view_tick, .excluded = cast.exclude.size()};
    const auto two = character(world, 2);
    if (!two || std::ranges::contains(cast.exclude, *two)) {
        return std::nullopt;
    }
    return api::CastHit{
        .entity = *two, .name = "player_2", .distance = 5.0F, .point = {}, .normal = {0.0F, 0.0F, 1.0F}};
}

struct Game {
    api::App app;

    explicit Game(const RifleConfig& config = {}) {
        app.world().insert_resource(config);
        app.world().insert_resource(LastShot{});
        app.world().insert_resource(api::LagCaster{.ray = &hits_player_two});
        install_rifle(app);
        EXPECT_TRUE(app.finish().has_value());
        for (const std::uint32_t id : {1U, 2U}) {
            const auto entity = app.world().spawn_named(gameplay_api::player_entity_name(PlayerId{.value = id}));
            EXPECT_TRUE(entity.has_value());
            const api::Entity player = entity.value_or(api::Entity{});
            app.world().add<PlayerId>(player, PlayerId{.value = id});
            app.world().add<gameplay_api::Health>(player, gameplay_api::Health::full(100));
            app.world().add<gameplay_api::LookAngles>(player);
            app.world().add<api::Transform>(player, api::Transform{.translation = {0.0F, 0.9F, 0.0F}});
        }
        app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
        ticks(1);
    }

    [[nodiscard]] api::World& world() {
        return app.world();
    }
    [[nodiscard]] bool run(const std::string& line) {
        return api::run_command_line(world(), line).has_value();
    }
    void ok(const std::string& line) {
        const auto result = api::run_command_line(world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? std::string() : result.error().message);
    }
    void ticks(int count) {
        for (int tick = 0; tick < count; ++tick) {
            app.run_fixed_tick();
        }
    }
    [[nodiscard]] std::vector<gameplay_api::DamageRequested> requests() {
        return gameplay_api::read_messages<gameplay_api::DamageRequested>(world());
    }
    void kill(std::uint32_t id) {
        const auto found = character(world(), id);
        ASSERT_TRUE(found.has_value());
        world().get<gameplay_api::Health>(found.value_or(api::Entity{})).apply_damage(100);
    }
    void hold(api::InputKey key) {
        world().resource<api::InputActions>().update_held([key](api::InputKey down) { return down == key; });
    }
    // The ids and times of the effects asked for since the last call.
    std::vector<std::pair<std::string, api::EffectTime>> effects() {
        std::vector<std::pair<std::string, api::EffectTime>> shown;
        for (const auto& effect : std::exchange(world().resource<api::VisualEffects>().requests, {})) {
            shown.emplace_back(effect.id, effect.time);
        }
        return shown;
    }
};

TEST(Rifle, AShotUsesARoundAndAsksForDamageAtTheShootersViewTick) {
    Game game;
    game.ok("rifle.fire 0 0 41.5");
    game.ok("assert.rifle_ammo 1 29");
    EXPECT_EQ(game.world().resource<LastShot>().view_tick, 41.5);
    const auto requests = game.requests();
    ASSERT_EQ(requests.size(), 1U);
    EXPECT_EQ(requests[0].target.value, 2U);
    EXPECT_EQ(requests[0].amount, 20U);
    EXPECT_EQ(requests[0].attacker, std::optional(PlayerId{.value = 1}));
    EXPECT_EQ(requests[0].cause, gameplay_api::DamageCause::Hitscan);
    EXPECT_EQ(gameplay_api::read_messages<gameplay_api::PlayerFired>(game.world()).size(), 1U)
        << "spawn protection ends";
}

TEST(Rifle, AClientPredictsAmmoButLeavesTheHitToTheServer) {
    Game game;
    game.world().resource<api::NetLocalClient>().client_id = 1;
    game.ok("rifle.fire 0 0");
    game.ok("assert.rifle_ammo 1 29");
    EXPECT_TRUE(game.requests().empty());
}

TEST(Rifle, TheFireRateHoldsAndTheMagazineReloadsByItself) {
    Game game;
    const int interval = 10;  // 0.15 s at 64 ticks per second, rounded up.
    game.ok("rifle.fire 0 0");
    EXPECT_FALSE(game.run("rifle.fire 0 0")) << "too soon";
    for (int shot = 1; shot < 30; ++shot) {
        game.ticks(interval);
        game.ok("rifle.fire 0 0");
    }
    game.ok("assert.rifle_ammo 1 0");
    game.ticks(interval);
    EXPECT_FALSE(game.run("rifle.fire 0 0")) << "empty";
    game.ticks(96);
    game.ok("assert.rifle_ammo 1 30");
}

TEST(Rifle, TheDeadNeitherShootNorAreHit) {
    Game game;
    game.kill(2);
    game.ok("rifle.fire 0 0");
    EXPECT_TRUE(game.requests().empty());
    EXPECT_EQ(game.world().resource<LastShot>().excluded, 2U);
    game.kill(1);
    game.ticks(20);
    EXPECT_FALSE(game.run("rifle.fire 0 0"));
    // A network input from the dead is silently ignored.
    game.world().resource<api::NetCommandSender>().client_id = 1;
    game.ok("rifle.fire 0 0");
    game.world().resource<api::NetCommandSender>().client_id.reset();
    game.ok("assert.rifle_ammo 1 29");
}

TEST(Rifle, AFinishedMatchStopsTheShooting) {
    Game game;
    const auto match = game.world().spawn_named("match");
    ASSERT_TRUE(match.has_value());
    game.world().add<gameplay_api::MatchState>(
        match.value_or(api::Entity{}),
        gameplay_api::MatchState{.phase = gameplay_api::MatchPhase::finished(std::nullopt, 10)});
    EXPECT_FALSE(game.run("rifle.fire 0 0"));
}

TEST(Rifle, RealDamageCountsAsAHitAndARespawnRefills) {
    Game game;
    game.ok("rifle.fire 0 0");
    game.ticks(1);
    gameplay_api::write_message(game.world(), gameplay_api::DamageApplied{.target = {.value = 2},
                                                                          .amount = 20,
                                                                          .attacker = PlayerId{.value = 1},
                                                                          .cause = gameplay_api::DamageCause::Hitscan,
                                                                          .remaining = 80});
    game.ticks(1);
    game.ok("assert.rifle_hits 1 1");
    gameplay_api::write_message(game.world(), gameplay_api::PlayerRespawned{.player = {.value = 1}, .spawn = {}});
    game.ticks(1);
    game.ok("assert.rifle_ammo 1 30");
    game.ok("assert.rifle_hits 1 1");
}

TEST(Rifle, ReloadRefillsAPartUsedMagazine) {
    Game game;
    EXPECT_FALSE(game.run("rifle.reload")) << "full";
    game.ok("rifle.fire 0 0");
    game.ok("rifle.reload");
    game.ticks(96);
    game.ok("assert.rifle_ammo 1 30");
}

TEST(Rifle, TheHeldButtonFiresAutomaticallyAtTheFireRate) {
    Game game;
    game.hold(api::InputKey::MouseLeft);
    game.ticks(100);
    // Shots in ticks 0, 10, .. 90 after the button went down.
    game.ok("assert.rifle_ammo 1 20");
}

TEST(Rifle, ANetworkClientQueuesItsShotsOneTickAheadAtTheSameRate) {
    Game game;
    game.world().resource<api::NetLocalClient>().client_id = 1;
    game.world().resource<api::NetInputQueue>().accepting = true;
    game.hold(api::InputKey::MouseLeft);
    std::vector<int> sent;
    for (int tick = 0; tick < 50; ++tick) {
        // As the engine does: queued lines run at the start of the tick.
        for (const std::string& line : std::exchange(game.world().resource<api::NetInputQueue>().lines, {})) {
            EXPECT_TRUE(line.starts_with("rifle.fire ")) << line;
            game.ok(line);
            sent.push_back(tick);
        }
        game.ticks(1);
    }
    EXPECT_EQ(sent, (std::vector<int>{1, 11, 21, 31, 41}));
    game.ok("assert.rifle_ammo 1 25");
}

TEST(Rifle, ATracerSpreadsEvenlyToTheEndOfTheShot) {
    const auto points = tracer_points(Vec3{}, Vec3{0.0F, 0.0F, -6.0F});
    ASSERT_EQ(points.size(), 9U);
    EXPECT_EQ(points.back().x, 0.0F);
    EXPECT_EQ(points.back().y, 0.0F);
    EXPECT_EQ(points.back().z, -6.0F);
    EXPECT_NEAR(points.front().z, -6.0F / 9.0F, 1.0e-6F);
    EXPECT_EQ(tracer_points(Vec3{}, Vec3{0.0F, 0.0F, -100.0F}).size(), 32U);
    EXPECT_TRUE(tracer_points(Vec3{1.0F, 1.0F, 1.0F}, Vec3{1.0F, 1.0F, 1.0F}).empty());
}

TEST(Rifle, AShotIsRecordedAndShownWithIdsOfItsNumber) {
    Game game;
    game.ok("rifle.fire 0 0");
    const auto shown = game.effects();
    const auto has = [&shown](const std::string& id) {
        return std::ranges::contains(shown, std::pair(id, api::EffectTime::Present));
    };
    EXPECT_TRUE(has("rifle/1/1/flash"));
    EXPECT_TRUE(has("rifle/1/1/0"));
    const auto shooter = character(game.world(), 1);
    ASSERT_TRUE(shooter.has_value());
    const RifleShot shot = game.world().get<RifleShot>(shooter.value_or(api::Entity{}));
    EXPECT_EQ(shot.count, 1U);
    EXPECT_EQ(shot.to, Vec3{});
    // A server shows its own judged shot once; it does not show it a second time as another's.
    game.ticks(2);
    EXPECT_TRUE(game.effects().empty());
}

TEST(Rifle, AClientShowsAnotherPlayersShotWhenItsViewGetsThere) {
    Game game;
    game.world().resource<api::NetLocalClient>().client_id = 1;
    game.ticks(1);
    const auto other = character(game.world(), 2);
    ASSERT_TRUE(other.has_value());
    game.world().add<RifleShot>(other.value_or(api::Entity{}),
                                RifleShot{.count = 1, .from = {0.0F, 1.0F, 0.0F}, .to = {0.0F, 1.0F, -3.0F}});
    game.ticks(3);
    const auto shown = game.effects();
    EXPECT_TRUE(std::ranges::contains(shown, std::pair(std::string("rifle/2/1/flash"), api::EffectTime::RemoteView)));
    EXPECT_EQ(std::ranges::count_if(shown, [](const auto& effect) { return effect.first.ends_with("flash"); }), 1);
}

TEST(Rifle, AShotAndAReloadAreEachHeardOncePerId) {
    Game game(RifleConfig{.shot_sound = gameplay_api::SoundCue{.path = "sounds/shot.wav", .volume = 0.5F},
                          .reload_sound = gameplay_api::SoundCue{.path = "sounds/reload.wav", .volume = 0.5F}});
    game.ok("rifle.fire 0 0");
    game.ok("rifle.reload");
    game.ticks(3);
    std::vector<std::string> heard;
    for (const auto& event : game.world().resource<api::SoundEvents>().requests) {
        if (heard.empty() || heard.back() != event.id) {
            heard.push_back(event.id);
        }
    }
    EXPECT_EQ(heard, (std::vector<std::string>{"rifle/1/1", "rifle/1/reload/1"}));
}

TEST(Rifle, WithAnInventoryTheRifleSpendsItsReserveAndNeedsItsWeaponItem) {
    Game game;
    const gameplay_api::ItemDefinition rounds{.id = {.value = "rounds"},
                                              .name = "Rounds",
                                              .kind = gameplay_api::ItemKind::ammo(gameplay_api::WeaponKind::Rifle),
                                              .max_count = 90};
    const gameplay_api::ItemDefinition gun{.id = {.value = "gun"},
                                           .name = "Rifle",
                                           .kind = gameplay_api::ItemKind::weapon_of(gameplay_api::WeaponKind::Rifle),
                                           .max_count = 1};
    game.world().resource<gameplay_api::ItemCatalog>().items = {rounds, gun};
    const auto shooter = character(game.world(), 1);
    ASSERT_TRUE(shooter.has_value());
    const api::Entity body = shooter.value_or(api::Entity{});
    game.world().add<gameplay_api::Inventory>(body, gameplay_api::Inventory(2));
    EXPECT_FALSE(game.run("rifle.fire 0 0")) << "not carried";
    game.world().get<gameplay_api::Inventory>(body).add(gun, 1);
    game.world().get<gameplay_api::Inventory>(body).add(rounds, 2);
    for (int shot = 0; shot < 3; ++shot) {
        game.ok("rifle.fire 0 0");
        game.ticks(10);
    }
    game.ok("rifle.reload");
    game.ticks(96);
    // 27 rounds left, two more came from the reserve.
    game.ok("assert.rifle_ammo 1 29");
    EXPECT_EQ(game.world().get<gameplay_api::Inventory>(body).count(rounds.id), 0U);
    EXPECT_FALSE(game.run("rifle.reload")) << "nothing left";
}

}  // namespace
}  // namespace retreat::modules_rifle
