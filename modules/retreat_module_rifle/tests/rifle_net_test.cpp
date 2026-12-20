// Shooting over a slow network, with the engine's NetHarness (no Rust test: the Rust build checked it by hand in the
// game): the server decides hits with lag compensation, and the server and both clients agree on ammunition, hits and
// health.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_view.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/render_smoothing.hpp"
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
#include "retreat_module_rifle/module.hpp"
#include "retreat_weapon_kit/trigger.hpp"

namespace retreat::modules_rifle {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;

// The target's sideways speed in metres per second; only the server moves it.
struct Running {
    float speed = 0.0F;
};

void run_target(api::World& world) {
    const float speed = world.resource<Running>().speed;
    const auto target = world.find_by_name("player_1");
    if (target && !world.resource<api::NetLocalClient>().client_id) {
        world.add<api::PhysicsVelocitySet>(*target, api::PhysicsVelocitySet{{speed, 0.0F, 0.0F}});
    }
}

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

// What character_visuals does on a client: other players are drawn a little in the past.
void interpolate_others(api::World& world) {
    const auto local = world.resource<api::NetLocalClient>().client_id;
    if (!local) {
        return;
    }
    std::vector<api::Entity> others;
    world.for_each_named_in_name_order<const PlayerId>([&](api::Entity entity, const PlayerId& player) {
        if (player.value != *local && !world.has<api::RemoteInterpolation>(entity)) {
            others.push_back(entity);
        }
    });
    for (const api::Entity entity : others) {
        world.add<api::RemoteInterpolation>(entity);
    }
}

void add_range_game(api::App& app) {
    engine_core::install_view(app);
    install_rifle(app);
    api::World& world = app.world();
    world.init_resource<Running>();
    const api::Entity ground = *world.spawn_named("ground");
    world.add<api::Transform>(ground, api::Transform{.translation = {0.0F, -0.5F, 0.0F}});
    world.add<api::PhysicsBody>(ground, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                         .shape = api::PhysicsShape::cuboid({100.0F, 0.5F, 100.0F})});
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("test.run_target", &run_target, {}, {}, {std::string(api::physics_control_set)}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.damage", &apply_damage, {}, {},
                                                                {std::string(gameplay_api::gameplay_damage_set)}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("test.interpolate", &interpolate_others));
}

void spawn_player(api::World& world, std::uint32_t id, float z) {
    const api::Entity player = *world.spawn_named(gameplay_api::player_entity_name(PlayerId{.value = id}));
    world.add<PlayerId>(player, PlayerId{.value = id});
    world.add<api::Transform>(player, api::Transform{.translation = {0.0F, 0.9F, z}});
    world.add<api::PhysicsBody>(player, api::PhysicsBody::character(0.5F, 0.4F));
    world.add<gameplay_api::Health>(player, gameplay_api::Health::full(100));
    world.add<gameplay_api::LookAngles>(player);
}

// True once `app` has the body of `player`.
[[nodiscard]] bool other_player_is_drawn(api::App& app, std::uint32_t player) {
    return gameplay_api::character_of(app.world(), PlayerId{.value = player}).has_value();
}

// Client 0 is player 0, shooting down -Z at player 1, twelve metres away.
std::unique_ptr<engine_netcore::NetHarness> range() {
    engine_netcore::HarnessConfig config;
    // A short link (4 ticks, one of jitter): a test takes 0.1 s, so it cannot simulate seconds.
    config.margin_ticks = 2;
    config.up = {.latency_ticks = 4, .jitter_ticks = 1, .loss = 0.0F};
    config.down = config.up;
    config.seed = 17;
    config.allowed_commands = {"rifle.fire", "rifle.reload"};
    auto harness = std::make_unique<engine_netcore::NetHarness>(config, 2, &add_range_game);
    EXPECT_TRUE(harness->run_until_joined(300));
    for (std::uint32_t index = 0; index < 2; ++index) {
        spawn_player(harness->server_app().world(), harness->client(index).id(), index == 0 ? 12.0F : 0.0F);
    }
    for (int waited = 0; waited < 120 && !other_player_is_drawn(harness->client_app(0), harness->client(1).id());
         ++waited) {
        harness->step();
    }
    return harness;
}

// Player 0's client fires at where it draws player 1, at the tick it draws it.
void fire_at_what_is_seen(engine_netcore::NetHarness& harness, bool compensated) {
    api::World& world = harness.client_app(0).world();
    const auto own = gameplay_api::character_of(world, PlayerId{.value = harness.client(0).id()});
    ASSERT_TRUE(own.has_value());
    // Where this client draws the other player: the server's past at its view tick.
    auto& past = world.resource<api::DrawnPast>();
    ASSERT_NE(past.fill, nullptr);
    past.fill(world);
    const auto drawn = past.bodies.find(gameplay_api::player_entity_name(PlayerId{.value = harness.client(1).id()}));
    ASSERT_NE(drawn, past.bodies.end());
    const auto& size = world.resource<gameplay_api::CharacterSize>();
    const auto aim =
        weapon_kit::aim_angles(size.eye(world.get<api::Transform>(*own).translation), drawn->second.translation);
    ASSERT_TRUE(aim.has_value());
    const double view_tick = compensated ? world.resource<api::NetViewTick>().view.value_or(0.0) : 0.0;
    if (compensated) {
        EXPECT_GT(view_tick, 0.0);
    }
    world.resource<api::NetInputQueue>().push(std::format("rifle.fire {} {} {}",
                                                          aim.value_or(gameplay_api::LookAngles{}).yaw,
                                                          aim.value_or(gameplay_api::LookAngles{}).pitch, view_tick));
}

const gameplay_api::WeaponStatus& rifle_of(api::App& app, std::uint32_t player) {
    api::World& world = app.world();
    const auto character = gameplay_api::character_of(world, PlayerId{.value = player});
    return *world.get<gameplay_api::Weapons>(character.value_or(api::Entity{})).of(gameplay_api::WeaponKind::Rifle);
}

std::uint32_t health_of(api::App& app, std::uint32_t player) {
    api::World& world = app.world();
    const auto character = gameplay_api::character_of(world, PlayerId{.value = player});
    return world.get<gameplay_api::Health>(character.value_or(api::Entity{})).current();
}

void expect_everyone_agrees(engine_netcore::NetHarness& harness, std::uint32_t health, std::uint32_t ammo,
                            std::uint32_t hits) {
    const std::uint32_t shooter = harness.client(0).id();
    const std::uint32_t target = harness.client(1).id();
    for (api::App* app : {&harness.server_app(), &harness.client_app(0), &harness.client_app(1)}) {
        EXPECT_EQ(health_of(*app, target), health);
        EXPECT_EQ(rifle_of(*app, shooter).ammo, ammo);
        EXPECT_EQ(rifle_of(*app, shooter).hits_landed, hits);
    }
}

TEST(RifleNet, AHitOnARunningTargetCountsAsTheShooterSawItAndEveryoneAgrees) {
    const auto harness = range();
    const std::uint32_t target = harness->client(1).id();
    harness->server_app().world().resource<Running>().speed = 6.0F;
    harness->run(28);
    fire_at_what_is_seen(*harness, true);
    // Predicted at once on the shooter's machine; the hit is the server's.
    harness->run(1);
    EXPECT_EQ(rifle_of(harness->client_app(0), harness->client(0).id()).ammo, 29U);
    EXPECT_EQ(health_of(harness->client_app(0), target), 100U);
    harness->server_app().world().resource<Running>().speed = 0.0F;
    harness->run(18);
    expect_everyone_agrees(*harness, 80, 29, 1);
}

TEST(RifleNet, TheSameShotWithoutTheViewTickMissesTheRunningTarget) {
    const auto harness = range();
    harness->server_app().world().resource<Running>().speed = 6.0F;
    harness->run(28);
    fire_at_what_is_seen(*harness, false);
    harness->run(1);
    harness->server_app().world().resource<Running>().speed = 0.0F;
    harness->run(18);
    expect_everyone_agrees(*harness, 100, 29, 0);
}

}  // namespace
}  // namespace retreat::modules_rifle
