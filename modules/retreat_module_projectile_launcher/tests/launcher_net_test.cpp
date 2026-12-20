// Rockets over a slow network, with the engine's NetHarness (no Rust test: the Rust build checked it by hand in the
// game): the shooter sees its predicted rocket at once, the server decides the blast, and the server and both clients
// agree on ammunition and health.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_core/view_install.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/weapon.hpp"
#include "retreat_module_projectile_launcher/module.hpp"
#include "retreat_module_projectile_launcher/state.hpp"

namespace retreat::modules_projectile_launcher {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;

// What the health module does.
void apply_damage(api::World& world) {
    for (const auto& request : gameplay_api::read_messages<gameplay_api::DamageRequested>(world)) {
        const auto target = gameplay_api::character_of(world, request.target);
        if (!target) {
            continue;
        }
        auto& health = world.get<gameplay_api::Health>(*target);
        health.apply_damage(request.amount);
        gameplay_api::write_message(world, gameplay_api::DamageApplied{.target = request.target,
                                                                       .amount = request.amount,
                                                                       .attacker = request.attacker,
                                                                       .cause = request.cause,
                                                                       .remaining = health.current()});
    }
}

void add_range_game(api::App& app) {
    engine_core::install_view(app);
    install_projectile_launcher(app);
    api::World& world = app.world();
    const api::Entity ground = *world.spawn_named("ground");
    world.add<api::Transform>(ground, api::Transform{.translation = {0.0F, -0.5F, 0.0F}});
    world.add<api::PhysicsBody>(ground, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                         .shape = api::PhysicsShape::cuboid({100.0F, 0.5F, 100.0F})});
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.damage", &apply_damage, {}, {},
                                                                {std::string(gameplay_api::gameplay_damage_set)}));
}

void spawn_player(api::World& world, std::uint32_t id, float z) {
    const api::Entity player = *world.spawn_named(gameplay_api::player_entity_name(PlayerId{.value = id}));
    world.add<PlayerId>(player, PlayerId{.value = id});
    world.add<api::Transform>(player, api::Transform{.translation = {0.0F, 0.9F, z}});
    world.add<api::PhysicsBody>(player, api::PhysicsBody::character(0.5F, 0.4F));
    world.add<gameplay_api::Health>(player, gameplay_api::Health::full(100));
    world.add<gameplay_api::LookAngles>(player);
}

// Client 0 is player 0, facing player 1 eight metres away down -Z.
std::unique_ptr<engine_netcore::NetHarness> range() {
    engine_netcore::HarnessConfig config;
    // A short link (4 ticks, one of jitter): a test takes 0.1 s, so it cannot simulate seconds.
    config.margin_ticks = 2;
    config.up = {.latency_ticks = 4, .jitter_ticks = 1, .loss = 0.0F};
    config.down = config.up;
    config.seed = 17;
    config.allowed_commands = {"launcher.fire", "launcher.reload"};
    auto harness = std::make_unique<engine_netcore::NetHarness>(config, 2, &add_range_game);
    EXPECT_TRUE(harness->run_until_joined(300));
    for (std::uint32_t index = 0; index < 2; ++index) {
        spawn_player(harness->server_app().world(), harness->client(index).id(), index == 0 ? 8.0F : 0.0F);
    }
    for (int waited = 0; waited < 120 && !gameplay_api::character_of(harness->client_app(0).world(),
                                                                     PlayerId{.value = harness->client(1).id()});
         ++waited) {
        harness->step();
    }
    return harness;
}

std::uint32_t ammo_of(api::App& app, std::uint32_t player) {
    api::World& world = app.world();
    const auto character = gameplay_api::character_of(world, PlayerId{.value = player});
    return world.get<gameplay_api::Weapons>(character.value_or(api::Entity{}))
        .of(gameplay_api::WeaponKind::Launcher)
        ->ammo;
}

std::uint32_t health_of(api::App& app, std::uint32_t player) {
    api::World& world = app.world();
    const auto character = gameplay_api::character_of(world, PlayerId{.value = player});
    return world.get<gameplay_api::Health>(character.value_or(api::Entity{})).current();
}

std::size_t rockets(api::App& app) {
    std::size_t count = 0;
    app.world().for_each_named_in_name_order<const Rocket>(
        [&](api::Entity entity, const Rocket&) { count += app.world().has<api::RetiredEntity>(entity) ? 0U : 1U; });
    return count;
}

TEST(LauncherNet, APredictedRocketBecomesTheServersAndEveryoneAgreesOnTheBlast) {
    const auto harness = range();
    const std::uint32_t shooter = harness->client(0).id();
    const std::uint32_t target = harness->client(1).id();
    const std::uint32_t magazine = ammo_of(harness->server_app(), shooter);
    harness->client_app(0).world().resource<api::NetInputQueue>().push("launcher.fire 0 0");
    // Predicted at once on the shooter's machine, before the server heard of it.
    harness->run(2);
    EXPECT_EQ(rockets(harness->client_app(0)), 1U);
    EXPECT_EQ(rockets(harness->server_app()), 0U);
    EXPECT_EQ(ammo_of(harness->client_app(0), shooter), magazine - 1);
    // The server's copy is the same entity: never a second one on the shooter's machine.
    std::size_t most = 0;
    // Until the rocket has flown, blown up and is gone on every machine (at most 150 ticks).
    const auto gone = [&] {
        return rockets(harness->server_app()) == 0U && rockets(harness->client_app(0)) == 0U &&
               rockets(harness->client_app(1)) == 0U;
    };
    for (int tick = 0; tick < 150 && (tick < 10 || !gone()); ++tick) {
        harness->step();
        most = std::max(most, rockets(harness->client_app(0)));
    }
    for (int tick = 0; tick < 8; ++tick) {  // the blast's last news reaches everyone
        harness->step();
        most = std::max(most, rockets(harness->client_app(0)));
    }
    EXPECT_EQ(most, 1U);
    const std::uint32_t health = health_of(harness->server_app(), target);
    EXPECT_LT(health, 100U);
    for (api::App* app : {&harness->server_app(), &harness->client_app(0), &harness->client_app(1)}) {
        EXPECT_EQ(health_of(*app, target), health);
        EXPECT_EQ(ammo_of(*app, shooter), magazine - 1);
        EXPECT_EQ(rockets(*app), 0U);
    }
}

}  // namespace
}  // namespace retreat::modules_projectile_launcher
