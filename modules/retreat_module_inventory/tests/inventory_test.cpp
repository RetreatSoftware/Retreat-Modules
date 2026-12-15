// The inventory alone: only the engine API and the contract. Replaces every test of
// crates/retreat_module_inventory/tests/inventory/main.rs:
// a_player_starts_with_the_loadout_and_grants_stop_at_the_limit, a_health_kit_is_used_only_when_it_helps,
// the_use_key_uses_a_kit_once_per_press, a_finished_match_stops_the_use_of_items,
// death_empties_it_and_says_what_was_lost_and_a_new_life_starts_over, a_new_match_resets_every_inventory,
// a_loadout_that_does_not_fit_is_refused_at_startup, every_use_is_heard_once.
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_inventory/config.hpp"
#include "retreat_module_inventory/module.hpp"

namespace retreat::modules_inventory {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;

gameplay_api::ItemCatalog catalog() {
    return gameplay_api::ItemCatalog{
        .items = {
            {.id = {.value = "rounds"},
             .name = "Rounds",
             .kind = gameplay_api::ItemKind::ammo(gameplay_api::WeaponKind::Rifle),
             .max_count = 90},
            {.id = {.value = "kit"}, .name = "Health kit", .kind = gameplay_api::ItemKind::heal(50), .max_count = 3}}};
}

// ItemsLost is written and cleared within a tick, so a system keeps it.
struct Lost {
    std::vector<gameplay_api::ItemsLost> messages;
};

void keep_lost(api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::ItemsLost>(world)) {
        world.resource<Lost>().messages.push_back(message);
    }
}

// Player 1, this machine's, with the loadout of one kit and 30 rounds.
struct Game {
    api::App app;
    api::Entity player;

    Game() {
        world().insert_resource(catalog());
        world().insert_resource(
            InventoryConfig{.slots = 2,
                            .loadout = {{{.value = "rounds"}, 30}, {{.value = "kit"}, 1}},
                            .use_sound = gameplay_api::SoundCue{.path = "sounds/heal.wav", .volume = 0.5F}});
        world().insert_resource(Lost{});
        install_inventory(app);
        app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.keep_lost", &keep_lost, {}, {},
                                                                    {std::string(gameplay_api::gameplay_drops_set)}));
        EXPECT_TRUE(app.finish().has_value());
        const auto entity = world().spawn_named(gameplay_api::player_entity_name(PlayerId{.value = 1}));
        EXPECT_TRUE(entity.has_value());
        player = entity.value_or(api::Entity{});
        world().add<PlayerId>(player, PlayerId{.value = 1});
        world().add<gameplay_api::Health>(player, gameplay_api::Health::full(100));
        world().add<api::Transform>(player, api::Transform{.translation = {2.0F, 1.0F, 3.0F}});
        world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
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
    void wound(std::uint32_t amount) {
        world().get<gameplay_api::Health>(player).apply_damage(amount);
    }
};

TEST(Inventory, APlayerStartsWithTheLoadoutAndGrantsStopAtTheLimit) {
    Game game;
    game.ok("assert.inventory 1 rounds 30");
    game.ok("assert.inventory 1 kit 1");
    game.ok("inventory.grant 1 kit 9");
    game.ticks(1);
    game.ok("assert.inventory 1 kit 3");
    EXPECT_FALSE(game.run("inventory.grant 1 gold 1"));
    EXPECT_FALSE(game.run("inventory.grant 7 kit 1"));
}

TEST(Inventory, AHealthKitIsUsedOnlyWhenItHelps) {
    Game game;
    EXPECT_FALSE(game.run("inventory.use kit")) << "full health";
    EXPECT_FALSE(game.run("inventory.use rounds"));
    game.wound(60);
    game.ok("inventory.use kit");
    const auto heals = gameplay_api::read_messages<gameplay_api::HealRequested>(game.world());
    ASSERT_EQ(heals.size(), 1U);
    EXPECT_EQ(heals[0].player.value, 1U);
    EXPECT_EQ(heals[0].amount, 50U);
    game.ok("assert.inventory 1 kit 0");
    EXPECT_FALSE(game.run("inventory.use kit")) << "none left";
    // A network input that came too late is silently ignored.
    game.world().resource<api::NetCommandSender>().client_id = 1;
    game.ok("inventory.use kit");
}

TEST(Inventory, TheUseKeyUsesAKitOncePerPress) {
    Game game;
    game.ok("inventory.grant 1 kit 2");
    game.wound(90);
    game.world().resource<api::InputActions>().update_held([](api::InputKey key) { return key == api::InputKey::E; });
    game.ticks(10);
    game.ok("assert.inventory 1 kit 2");
}

TEST(Inventory, AFinishedMatchStopsTheUseOfItems) {
    Game game;
    game.wound(60);
    const auto match = game.world().spawn_named("match");
    ASSERT_TRUE(match.has_value());
    game.world().add<gameplay_api::MatchState>(
        match.value_or(api::Entity{}),
        gameplay_api::MatchState{.phase = gameplay_api::MatchPhase::finished(std::nullopt, 10)});
    EXPECT_FALSE(game.run("inventory.use kit"));
}

TEST(Inventory, DeathEmptiesItAndSaysWhatWasLostAndANewLifeStartsOver) {
    Game game;
    gameplay_api::write_message(
        game.world(), gameplay_api::PlayerDied{
                          .victim = {.value = 1}, .killer = std::nullopt, .cause = gameplay_api::DamageCause::World});
    game.ticks(1);
    game.ok("assert.inventory 1 rounds 0");
    const auto& lost = game.world().resource<Lost>().messages;
    ASSERT_EQ(lost.size(), 1U);
    EXPECT_EQ(lost[0].at.x, 2.0F);
    EXPECT_EQ(lost[0].at.y, 1.0F);
    EXPECT_EQ(lost[0].at.z, 3.0F);
    EXPECT_EQ(lost[0].items.size(), 2U);
    gameplay_api::write_message(game.world(), gameplay_api::PlayerRespawned{.player = {.value = 1}, .spawn = {}});
    game.ticks(1);
    game.ok("assert.inventory 1 rounds 30");
}

TEST(Inventory, ANewMatchResetsEveryInventory) {
    Game game;
    game.ok("inventory.grant 1 rounds 40");
    game.ticks(1);
    gameplay_api::write_message(game.world(), gameplay_api::MatchRestarted{});
    game.ticks(1);
    game.ok("assert.inventory 1 rounds 30");
}

TEST(Inventory, ALoadoutThatDoesNotFitIsRefusedAtStartup) {
    api::App app;
    app.world().insert_resource(catalog());
    app.world().insert_resource(
        InventoryConfig{.slots = 2, .loadout = {{{.value = "kit"}, 9}}, .use_sound = std::nullopt});
    try {
        install_inventory(app);
        ADD_FAILURE() << "the loadout was accepted";
    } catch (const api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("does not fit"), std::string::npos) << error.what();
    }
}

TEST(Inventory, EveryUseIsHeardOnce) {
    Game game;
    game.ok("inventory.grant 1 kit 1");
    game.ticks(1);
    for (int use = 0; use < 2; ++use) {
        game.wound(10);
        game.ok("inventory.use kit");
        game.ticks(3);
    }
    std::vector<std::string> heard;
    for (const auto& event : game.world().resource<api::SoundEvents>().requests) {
        heard.push_back(event.id);
    }
    EXPECT_EQ(heard, (std::vector<std::string>{"item/1/1", "item/1/2"}));
}

}  // namespace
}  // namespace retreat::modules_inventory
