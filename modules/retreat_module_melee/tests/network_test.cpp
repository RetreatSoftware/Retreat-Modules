// Melee over the network (new in C++; the Rust build checked it in Retreat-Arena): a client swings at once (predicted),
// the server alone judges the hit (lag-compensated cast), and both agree afterwards, with latency, jitter and loss. A
// real server and client with real physics, joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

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
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_module_melee/module.hpp"

namespace retreat::modules_melee {
namespace {

namespace api = engine_api;
using gameplay_api::PlayerId;

// What each machine saw of the hits asked for (a resource on that machine's world).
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

void melee_game(api::App& app) {
    api::World& world = app.world();
    const api::Entity ground = world.spawn_named("ground").value_or(api::Entity{});
    world.add<api::Transform>(ground, api::Transform{.translation = {0.0F, -0.5F, 0.0F}});
    world.add<api::PhysicsBody>(ground, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                         .shape = api::PhysicsShape::cuboid({100.0F, 0.5F, 100.0F})});
    // Quick bare hands: a test takes 0.1 s, so it cannot wait out the 0.6 s swing of the defaults (the rules are the
    // same at any length; the swing's damage and reach are the defaults').
    MeleeConfig config;
    config.fists.attack_seconds = 0.2F;
    world.insert_resource(config);
    install_melee(app);
    world.init_resource<HitCount>();
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("test.count_hits", &count_hits, {std::string(gameplay_api::gameplay_act_set)}));
}

struct Session {
    engine_netcore::NetHarness harness;
    std::string name;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        // A short link (2 ticks, one of jitter: lines still swap places), a swing predicted before the server hears of
        // it.
        made.margin_ticks = 2;
        made.seed = 11;
        made.up = {.latency_ticks = 2, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"melee.swing", "melee.guard"};
        return made;
    }
    explicit Session(float loss) : harness(config(loss), 1, &melee_game) {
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
        world.add<gameplay_api::Vitals>(body, gameplay_api::Vitals::full(60, 0));
        // A fixed dummy a metre and a half ahead (-Z), at chest height.
        const api::Entity dummy = world.spawn_named("dummy").value_or(api::Entity{});
        world.add<api::Transform>(dummy, api::Transform{.translation = {0.0F, 1.0F, -1.5F}});
        world.add<api::PhysicsBody>(dummy, api::PhysicsBody{.kind = api::PhysicsBodyKind::Fixed,
                                                            .shape = api::PhysicsShape::cuboid({0.5F, 1.0F, 0.25F})});
        world.add<gameplay_api::Health>(dummy, gameplay_api::Health::full(1000));
        world.add<gameplay_api::CombatFaction>(
            dummy, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Monster});
        for (int waited = 0; waited < 120 && state(harness.client_app(0)) == nullptr; ++waited) {
            harness.step();
        }
    }
    [[nodiscard]] const MeleeState* state(api::App& app) {
        const auto body = app.world().find_by_name(name);
        return body ? app.world().try_get<const MeleeState>(*body) : nullptr;
    }
    void swing() {
        gameplay_api::issue(harness.client_app(0).world(), "melee.swing 0 0 0");
    }
};

void expect_server_judges_and_both_agree(float loss) {
    Session session(loss);
    ASSERT_NE(session.state(session.harness.client_app(0)), nullptr) << "the character is replicated";
    constexpr int swing_count = 3;
    for (int index = 1; index <= swing_count; ++index) {
        session.swing();
        // Predicted: the client counts the swing before the server could have heard of it.
        session.harness.run(1);
        const MeleeState* client = session.state(session.harness.client_app(0));
        ASSERT_NE(client, nullptr);
        EXPECT_EQ(client->swings, static_cast<std::uint32_t>(index)) << "swing " << index << " is predicted";
        // Past the recovery of the quick bare hands.
        session.harness.run(40);
    }
    session.harness.run(20);
    const auto& server_hits = session.harness.server_app().world().resource<HitCount>();
    const auto& client_hits = session.harness.client_app(0).world().resource<HitCount>();
    EXPECT_EQ(server_hits.requested, static_cast<std::uint32_t>(swing_count))
        << "the server hit the dummy once per swing";
    EXPECT_EQ(server_hits.amount, 4U * swing_count);
    EXPECT_EQ(client_hits.requested, 0U) << "a client only predicts, it never judges a hit";
    const MeleeState* server = session.state(session.harness.server_app());
    const MeleeState* client = session.state(session.harness.client_app(0));
    ASSERT_NE(server, nullptr);
    ASSERT_NE(client, nullptr);
    EXPECT_EQ(server->swings, static_cast<std::uint32_t>(swing_count));
    EXPECT_EQ(*client, *server) << "the client ends where the server says";
    EXPECT_EQ(session.harness.client(0).stats().refused_rollbacks, 0U);
}

TEST(MeleeNetwork, TheServerJudgesEverySwingAndTheClientAgreesUnderLatency) {
    expect_server_judges_and_both_agree(0.0F);
}

TEST(MeleeNetwork, TheServerJudgesEverySwingAndTheClientAgreesUnderLatencyAndLoss) {
    expect_server_judges_and_both_agree(0.08F);
}

}  // namespace
}  // namespace retreat::modules_melee
