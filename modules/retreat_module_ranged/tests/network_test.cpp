// Ranged over the network (new in C++): the shooter's client shows the arrow at once (a predicted entity), the server
// alone judges the hit, and the arrow ends up one entity on both machines, with latency, jitter and loss. A real
// server and client with real physics, joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "retreat_combat_kit/testing.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_ranged/module.hpp"

namespace retreat::modules_ranged {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;

struct HitCount {
    std::uint32_t requested = 0;
    std::uint32_t amount = 0;
};

void count_hits(api::World& world) {
    auto& count = world.resource<HitCount>();
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        ++count.requested;
        count.amount += hit.amount;
    }
}

gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase bow;
    bow.id = "bow";
    bow.name = "Bow";
    bow.size = {1, 3};
    bow.slots = {gameplay_api::EquipSlot::MainHand};
    bow.two_handed = true;
    bow.max_stack = 1;
    bow.weapon = gameplay_api::WeaponProfile{
        .style = gameplay_api::WeaponStyle::Bow, .damage = 10, .attack_seconds = 0.5F, .reach = 30.0F, .cost = 8};
    gameplay_api::ItemRarity common;
    common.id = "common";
    common.name = "Common";
    common.weight = 1;
    gameplay_api::GridItemCatalog result;
    result.bases = {bow};
    result.rarities = {common};
    return result;
}

void ranged_game(api::App& app) {
    api::World& world = app.world();
    app.insert_resource(catalog());
    const api::Entity ground = world.spawn_named("ground").value_or(api::Entity{});
    world.add<api::Transform>(ground, api::Transform{.translation = {0.0F, -0.5F, 0.0F}});
    world.add<api::PhysicsBody>(ground, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                         .shape = api::PhysicsShape::cuboid({100.0F, 0.5F, 100.0F})});
    install_ranged(app);
    world.init_resource<HitCount>();
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("test.count_hits", &count_hits, {std::string(gameplay_api::gameplay_act_set)}));
}

[[nodiscard]] std::uint32_t arrows_flying(api::App& app) {
    std::uint32_t flying = 0;
    app.world().for_each_named_in_name_order<const gameplay_api::Projectile>(
        [&flying](api::Entity, const gameplay_api::Projectile& projectile) {
            if (projectile.source == gameplay_api::ProjectileSource::Ranged && projectile.ended == 0) {
                ++flying;
            }
        });
    return flying;
}

struct Session {
    engine_netcore::NetHarness harness;
    std::string name;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        // A short link (2 ticks, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
        // seconds.
        made.margin_ticks = 2;
        made.seed = 5;
        made.up = {.latency_ticks = 2, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"ranged.shoot"};
        return made;
    }
    explicit Session(float loss) : harness(config(loss), 1, &ranged_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        const PlayerId player{.value = harness.client(0).id()};
        name = gameplay_api::player_entity_name(player);
        api::World& world = harness.server_app().world();
        const gameplay_api::CharacterSize size{};
        const api::Entity body = world.spawn_named(name).value_or(api::Entity{});
        world.add<PlayerId>(body, player);
        world.add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
        world.add<api::Transform>(body, api::Transform{.translation = {0.0F, size.height / 2.0F, 0.0F}});
        world.add<api::PhysicsBody>(body, api::PhysicsBody::character(size.capsule_half_height(), size.radius));
        world.add<gameplay_api::Health>(body, gameplay_api::Health::full(100));
        world.add<gameplay_api::CombatFaction>(body, gameplay_api::CombatFaction{});
        world.add<gameplay_api::Vitals>(body, gameplay_api::Vitals::full(100, 0));
        combat_kit::testing::equip(world, {.value = "ada-1"}, player, "bow", gameplay_api::EquipSlot::MainHand);
        // A fixed dummy 10 m ahead (-Z), at chest height, in the arrow's way.
        const api::Entity dummy = world.spawn_named("dummy").value_or(api::Entity{});
        world.add<api::Transform>(dummy, api::Transform{.translation = {0.0F, 1.3F, -10.0F}});
        world.add<api::PhysicsBody>(dummy, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                            .shape = api::PhysicsShape::cuboid({0.5F, 1.0F, 0.25F})});
        world.add<gameplay_api::Health>(dummy, gameplay_api::Health::full(1000));
        world.add<gameplay_api::CombatFaction>(
            dummy, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Monster});
        for (int waited = 0; waited < 120 && !harness.client_app(0).world().find_by_name(name); ++waited) {
            harness.step();
        }
    }
};

void expect_one_arrow_one_hit(float loss) {
    Session session(loss);
    api::App& client = session.harness.client_app(0);
    api::App& server = session.harness.server_app();
    gameplay_api::issue(client.world(), "ranged.shoot 0 0");
    session.harness.run(1);
    EXPECT_EQ(arrows_flying(client), 1U) << "the shooter sees its arrow at once, before the server heard of it";
    EXPECT_EQ(arrows_flying(server), 0U);
    // Until the arrow has flown and hit, on the server and on the shooter's machine (at most 120 ticks).
    for (int waited = 0; waited < 120 && (waited < 6 || server.world().resource<HitCount>().requested == 0U ||
                                          arrows_flying(client) != 0U || arrows_flying(server) != 0U);
         ++waited) {
        session.harness.step();
    }
    session.harness.run(8);  // a second hit would have come by now
    EXPECT_EQ(arrows_flying(client), 0U);
    EXPECT_EQ(arrows_flying(server), 0U);
    const auto& server_hits = server.world().resource<HitCount>();
    EXPECT_EQ(server_hits.requested, 1U) << "one arrow, one hit, decided by the server";
    EXPECT_EQ(client.world().resource<HitCount>().requested, 0U) << "a client never judges a hit";
    EXPECT_EQ(session.harness.client(0).stats().refused_rollbacks, 0U);
}

TEST(RangedNetwork, TheShootersArrowIsPredictedAndTheServerJudgesOneHitUnderLatency) {
    expect_one_arrow_one_hit(0.0F);
}

TEST(RangedNetwork, TheShootersArrowIsPredictedAndTheServerJudgesOneHitUnderLatencyAndLoss) {
    expect_one_arrow_one_hit(0.08F);
}

}  // namespace
}  // namespace retreat::modules_ranged
