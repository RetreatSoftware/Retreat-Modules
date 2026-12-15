// Replaces the tests of `tests/abilities/main.rs`: abilities with only the contract: knowing, paying, cooldowns and the
// effects that need no physics (burst, heal, buff, dash).
#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/attack_timing.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/schedule.hpp"
#include "retreat_gameplay_api/shown_actions.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_abilities/module.hpp"

namespace retreat::modules_abilities {
namespace {

namespace api = engine_api;

struct Hit {
    api::Entity target;
    std::uint32_t amount;
};
struct Hits {
    std::vector<Hit> list;
};

void collect(api::World& world) {
    for (const auto& hit : gameplay_api::read_messages<gameplay_api::HitRequested>(world)) {
        world.resource<Hits>().list.push_back({.target = hit.target, .amount = hit.amount});
    }
}

gameplay_api::AbilityCatalog catalog() {
    const auto ability = [](const char* id, std::uint32_t mana, float cooldown_seconds,
                            gameplay_api::AbilityEffect effect) {
        return gameplay_api::AbilityDef{
            .id = id, .name = id, .mana = mana, .stamina = 0, .cooldown_seconds = cooldown_seconds, .effect = effect};
    };
    return gameplay_api::AbilityCatalog{
        .abilities = {
            ability("nova", 10, 2.0F, gameplay_api::AbilityEffect::burst(3.0F, 10)),
            ability("mend", 5, 1.0F, gameplay_api::AbilityEffect::heal(30)),
            ability("rally", 0, 0.0F, gameplay_api::AbilityEffect::buff(gameplay_api::StatKind::Strength, 5, 1.0F)),
            ability("leap", 0, 0.0F, gameplay_api::AbilityEffect::dash(15.0F, 0.25F))}};
}

class AbilitiesApp {
public:
    AbilitiesApp() {
        app.insert_resource(catalog());
        install_abilities(app);
        app.world().init_resource<Hits>();
        app.add_system(api::Schedule::FixedUpdate,
                       api::system_desc("test.collect", &collect, {std::string(gameplay_api::gameplay_act_set)}));
        EXPECT_TRUE(app.finish().has_value());
        api::World& world = app.world();
        ada = world.spawn_named("ada").value_or(api::Entity{});
        world.add<gameplay_api::PlayerId>(ada, gameplay_api::PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(
            ada, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
        world.add<api::Transform>(ada, api::Transform{.translation = {0.0F, 1.0F, 0.0F}});
        world.add<gameplay_api::Health>(ada, gameplay_api::Health::full(100));
        world.add<gameplay_api::CombatFaction>(ada, gameplay_api::CombatFaction{});
        world.add<gameplay_api::Vitals>(ada, gameplay_api::Vitals::full(50, 20));
        world.add<gameplay_api::KnownAbilities>(ada,
                                                gameplay_api::KnownAbilities{.abilities = {"nova", "mend", "rally"}});
        rat = spawn_monster("rat", 2.0F);
        spawn_monster("far_rat", 9.0F);
        tick();
    }
    api::Entity spawn_monster(const char* name, float x) {
        api::World& world = app.world();
        const api::Entity monster = world.spawn_named(name).value_or(api::Entity{});
        world.add<api::Transform>(monster, api::Transform{.translation = {x, 1.0F, 0.0F}});
        world.add<gameplay_api::Health>(monster, gameplay_api::Health::full(20));
        world.add<gameplay_api::CombatFaction>(
            monster, gameplay_api::CombatFaction{.kind = gameplay_api::CombatFaction::Kind::Monster});
        return monster;
    }
    void tick(std::uint32_t count = 1) {
        for (std::uint32_t index = 0; index < count; ++index) {
            app.run_fixed_tick();
        }
    }
    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = api::run_command_line(app.world(), line);
        return result ? std::string() : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    // Casts as player 0's input, then one tick.
    void cast(const std::string& ability) {
        app.world().resource<api::NetCommandSender>().client_id = 0;
        ok("abilities.cast " + ability + " 0 0");
        app.world().resource<api::NetCommandSender>().client_id.reset();
        tick();
    }
    [[nodiscard]] const std::vector<Hit>& hits() {
        return app.world().resource<Hits>().list;
    }
    [[nodiscard]] std::uint32_t mana() {
        return app.world().get<const gameplay_api::Vitals>(ada).mana();
    }
    void cast_at_350_milliseconds() {
        app.world().insert_resource(gameplay_api::AttackTiming{.cast_seconds = 0.35F});
    }

    api::App app;
    api::Entity ada{};
    api::Entity rat{};
};

TEST(Abilities, ABurstHurtsWhatIsNearCostsManaAndWaitsForItsCooldown) {
    AbilitiesApp app;
    app.cast("nova");
    ASSERT_EQ(app.hits().size(), 1U) << "only the near rat";
    EXPECT_EQ(app.hits()[0].target, app.rat);
    EXPECT_EQ(app.hits()[0].amount, 10U);
    EXPECT_EQ(app.mana(), 10U);
    app.cast("nova");
    app.ok("assert.ability_casts ada 1");
    app.tick(128);
    app.cast("nova");
    app.ok("assert.ability_casts ada 2");
    // No mana left for a third.
    app.tick(128);
    app.cast("nova");
    app.ok("assert.ability_casts ada 2");
}

TEST(Abilities, OnlyKnownAbilitiesAreCast) {
    AbilitiesApp app;
    app.cast("leap");
    app.ok("assert.ability_casts ada 0");
}

TEST(Abilities, HealAndBuffActOnTheCasterAndTheBuffRunsOut) {
    AbilitiesApp app;
    auto hurt = gameplay_api::Health::full(100);
    hurt.apply_damage(50);
    app.app.world().add<gameplay_api::Health>(app.ada, hurt);
    app.cast("mend");
    EXPECT_EQ(app.app.world().get<const gameplay_api::Health>(app.ada).current(), 80U);
    app.cast("rally");
    app.ok("assert.buff ada strength 5");
    EXPECT_TRUE(app.app.world().has<gameplay_api::StopSprint>(app.ada)) << "a cast cancels the sprint";
    app.tick(64);
    app.ok("assert.buff ada strength 0");
}

TEST(Abilities, ADashPushesTheCasterForward) {
    AbilitiesApp app;
    app.app.world().add<gameplay_api::KnownAbilities>(app.ada, gameplay_api::KnownAbilities{.abilities = {"leap"}});
    app.cast("leap");
    const auto push = app.app.world().get<const gameplay_api::ForcedMotion>(app.ada);
    EXPECT_EQ(push.ticks_left, 16U);
    EXPECT_LT(push.velocity.z, -14.9F);
}

TEST(Abilities, AnAbilityTakesEffectAtItsCastTimeAndNotBefore) {
    AbilitiesApp app;
    // A cast's effect 0.35 s after it starts: 23 ticks.
    app.cast_at_350_milliseconds();
    app.cast("nova");
    EXPECT_EQ(app.mana(), 10U) << "paid at the start";
    EXPECT_EQ(app.app.world().get<const gameplay_api::ShownActions>(app.ada).abilities, 1U);
    // `cast` ran one tick after the command.
    for (int index = 1; index < 23; ++index) {
        EXPECT_TRUE(app.hits().empty()) << "not before its time";
        app.tick();
    }
    EXPECT_TRUE(app.hits().empty());
    app.tick();
    ASSERT_EQ(app.hits().size(), 1U);
    EXPECT_EQ(app.hits()[0].target, app.rat);
    EXPECT_EQ(app.hits()[0].amount, 10U);
}

TEST(Abilities, ACasterThatDiesBeforeTheEffectTimeCastsNothing) {
    AbilitiesApp app;
    app.cast_at_350_milliseconds();
    app.cast("nova");
    auto health = app.app.world().get<const gameplay_api::Health>(app.ada);
    health.apply_damage(1000);
    app.app.world().add<gameplay_api::Health>(app.ada, health);
    app.tick(64);
    EXPECT_TRUE(app.hits().empty());
}

TEST(Abilities, ACasterHitBeforeTheEffectTimeCastsNothing) {
    AbilitiesApp app;
    app.cast_at_350_milliseconds();
    app.cast("nova");
    app.tick();
    gameplay_api::write_message(app.app.world(),
                                gameplay_api::HitApplied{.target = app.ada, .amount = 1, .remaining = 99});
    app.tick(64);
    EXPECT_TRUE(app.hits().empty());
}

// The hit reaction (the user's rule, 2026-12-09): no ability starts while the contract's HitStun holds, and its cost is
// not spent.
TEST(Abilities, NoAbilityIsCastWhileReelingFromAHit) {
    AbilitiesApp app;
    app.app.world().add<gameplay_api::HitStun>(app.ada, gameplay_api::HitStun{.ticks_left = 20});
    app.cast("nova");
    app.ok("assert.ability_casts ada 0");
    EXPECT_TRUE(app.hits().empty());
    EXPECT_EQ(app.mana(), 20U);
    app.app.world().add<gameplay_api::HitStun>(app.ada, gameplay_api::HitStun{.ticks_left = 0});
    app.cast("nova");
    app.ok("assert.ability_casts ada 1");
}

}  // namespace
}  // namespace retreat::modules_abilities
