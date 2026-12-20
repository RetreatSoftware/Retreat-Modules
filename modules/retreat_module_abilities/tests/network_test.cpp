// Abilities over the network (new in C++): a client casts at once (predicted: its cooldown, mana and buff), the server
// alone judges the burst's hits, and both agree afterwards, with latency, jitter and loss. A real server and client
// joined by the engine's in-process network (NetHarness).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_abilities/module.hpp"

namespace retreat::modules_abilities {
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

void abilities_game(api::App& app) {
    app.insert_resource(gameplay_api::AbilityCatalog{
        .abilities = {gameplay_api::AbilityDef{.id = "nova",
                                               .name = "nova",
                                               .mana = 10,
                                               .stamina = 0,
                                               .cooldown_seconds = 0.3F,  // short: a test takes 0.1 s
                                               .effect = gameplay_api::AbilityEffect::burst(3.0F, 10)},
                      gameplay_api::AbilityDef{
                          .id = "rally",
                          .name = "rally",
                          .mana = 0,
                          .stamina = 0,
                          .cooldown_seconds = 0.0F,
                          .effect = gameplay_api::AbilityEffect::buff(gameplay_api::StatKind::Strength, 5, 30.0F)}}});
    install_abilities(app);
    app.world().init_resource<HitCount>();
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("test.count_hits", &count_hits, {std::string(gameplay_api::gameplay_act_set)}));
}

[[nodiscard]] std::string error_of(api::App& app, const std::string& line) {
    const auto result = api::run_command_line(app.world(), line);
    return result ? std::string() : result.error().message;
}

struct Session {
    engine_netcore::NetHarness harness;
    std::string name;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        // A short link (2 ticks, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
        // seconds.
        made.margin_ticks = 2;
        made.seed = 3;
        made.up = {.latency_ticks = 2, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"abilities.cast"};
        return made;
    }
    explicit Session(float loss) : harness(config(loss), 1, &abilities_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        const PlayerId player{.value = harness.client(0).id()};
        name = gameplay_api::player_entity_name(player);
        api::World& world = harness.server_app().world();
        const api::Entity body = world.spawn_named(name).value_or(api::Entity{});
        world.add<PlayerId>(body, player);
        world.add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
        world.add<api::Transform>(body, api::Transform{.translation = {0.0F, 1.0F, 0.0F}});
        world.add<gameplay_api::Health>(body, gameplay_api::Health::full(100));
        world.add<gameplay_api::CombatFaction>(body, gameplay_api::CombatFaction{});
        world.add<gameplay_api::Vitals>(body, gameplay_api::Vitals::full(50, 50));
        world.add<gameplay_api::KnownAbilities>(body, gameplay_api::KnownAbilities{.abilities = {"nova", "rally"}});
        // A monster two metres away, inside the burst.
        const api::Entity monster = world.spawn_named("rat").value_or(api::Entity{});
        world.add<api::Transform>(monster, api::Transform{.translation = {2.0F, 1.0F, 0.0F}});
        world.add<gameplay_api::Health>(monster, gameplay_api::Health::full(1000));
        world.add<gameplay_api::CombatFaction>(
            monster, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Monster});
        for (int waited = 0; waited < 120 && !harness.client_app(0).world().find_by_name(name); ++waited) {
            harness.step();
        }
    }
    void cast(const std::string& ability) {
        gameplay_api::issue(harness.client_app(0).world(), "abilities.cast " + ability + " 0 0 0");
    }
    [[nodiscard]] std::uint32_t casts(api::App& app) {
        const auto body = app.world().find_by_name(name);
        const auto* state = body ? app.world().try_get<const gameplay_api::AbilityCooldowns>(*body) : nullptr;
        return state != nullptr ? state->casts : 0;
    }
};

void expect_server_judges_and_both_agree(float loss) {
    Session session(loss);
    api::App& client = session.harness.client_app(0);
    api::App& server = session.harness.server_app();
    ASSERT_EQ(session.casts(client), 0U);
    session.cast("nova");
    session.harness.run(1);
    EXPECT_EQ(session.casts(client), 1U) << "the cast is predicted";
    EXPECT_EQ(session.casts(server), 0U) << "the server has not heard of it yet";
    session.harness.run(8);
    session.cast("rally");
    session.harness.run(22);
    // The 0.3 s of cooldown are over: a second nova.
    session.cast("nova");
    for (int waited = 0; waited < 120 && (session.casts(server) < 3U || session.casts(client) < 3U); ++waited) {
        session.harness.step();
    }
    session.harness.run(6);  // nothing more happens
    EXPECT_EQ(session.casts(server), 3U);
    EXPECT_EQ(session.casts(client), 3U);
    const auto& server_hits = server.world().resource<HitCount>();
    EXPECT_EQ(server_hits.requested, 2U) << "the server judged one hit per burst";
    EXPECT_EQ(server_hits.amount, 20U);
    EXPECT_EQ(client.world().resource<HitCount>().requested, 0U) << "a client never judges a hit";
    EXPECT_EQ(error_of(server, "assert.buff " + session.name + " strength 5"), "");
    EXPECT_EQ(error_of(client, "assert.buff " + session.name + " strength 5"), "") << "the buff agrees on the client";
    EXPECT_EQ(session.harness.client(0).stats().refused_rollbacks, 0U);
}

TEST(AbilitiesNetwork, TheServerJudgesEveryBurstAndTheClientAgreesUnderLatency) {
    expect_server_judges_and_both_agree(0.0F);
}

TEST(AbilitiesNetwork, TheServerJudgesEveryBurstAndTheClientAgreesUnderLatencyAndLoss) {
    expect_server_judges_and_both_agree(0.08F);
}

}  // namespace
}  // namespace retreat::modules_abilities
