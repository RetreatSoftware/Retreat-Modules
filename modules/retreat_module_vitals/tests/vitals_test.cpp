// Vitals with only the engine and the contract. Replaces crates/retreat_module_vitals/tests/vitals/main.rs, one test
// each: pools_start_full_from_stats_and_follow_them, stamina_rests_after_spending_then_regenerates_and_mana_always_does,
// the_dead_do_not_regenerate, regeneration_per_tick_is_rounded_the_same_everywhere.
#include <gtest/gtest.h>

#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_vitals/module.hpp"
#include "retreat_module_vitals/regen.hpp"

namespace retreat::modules_vitals {
namespace {

using gameplay_api::Vitals;

class VitalsApp {
public:
    explicit VitalsApp(const VitalsConfig& config = {}) {
        app.insert_resource(config);
        install_vitals(app);
        EXPECT_TRUE(app.finish().has_value());
        body = app.world().spawn_named("ada").value_or(engine_api::Entity{});
        app.world().add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = 0});
        app.world().add<gameplay_api::PlayingCharacter>(
            body, gameplay_api::PlayingCharacter{
                      .id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    }

    void ticks(std::uint32_t count) {
        for (std::uint32_t index = 0; index < count; ++index) {
            app.run_fixed_tick();
        }
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    engine_api::App app;
    engine_api::Entity body{};
};

TEST(Vitals, PoolsStartFullFromStatsAndFollowThem) {
    VitalsApp app;
    app.ticks(1);
    app.ok("assert.vitals ada 100 50");
    app.app.world().add<gameplay_api::CharacterStats>(app.body,
                                                      gameplay_api::CharacterStats{.max_stamina = 120, .max_mana = 80});
    app.ticks(1);
    app.ok("assert.vitals ada 120 80");
}

TEST(Vitals, StaminaRestsAfterSpendingThenRegeneratesAndManaAlwaysDoes) {
    VitalsApp app;
    app.ticks(1);
    app.ok("vitals.set ada 0 0");
    app.app.world().get<Vitals>(app.body).stamina_rest_ticks = 32;
    app.ticks(32);
    const Vitals rested = app.app.world().get<Vitals>(app.body);
    EXPECT_EQ(rested.stamina_milli, 0U) << "still resting";
    EXPECT_GT(rested.mana_milli, 0U) << "mana regenerates at once";
    // About one second at 25 per second, then the pools fill up.
    app.ticks(64);
    app.ok("assert.vitals ada 25 2");
    app.ticks(64 * 10);
    app.ok("assert.vitals ada 100 22");
}

TEST(Vitals, TheDeadDoNotRegenerate) {
    VitalsApp app;
    app.ticks(1);
    app.ok("vitals.set ada 0 0");
    gameplay_api::Health health = gameplay_api::Health::full(10);
    health.apply_damage(10);
    app.app.world().add<gameplay_api::Health>(app.body, health);
    app.ticks(200);
    app.ok("assert.vitals ada 0 0");
}

TEST(Vitals, RegenerationPerTickIsRoundedTheSameEverywhere) {
    // 1/64 s as the engine's fixed tick.
    EXPECT_EQ(milli_per_tick(25.0F, engine_api::default_fixed_timestep_ns), 391U);
    Vitals vitals = Vitals::full(10, 10);
    vitals.stamina_milli = 9'900;
    regenerate(vitals, 391, 0);
    EXPECT_EQ(vitals.stamina_milli, 10'000U);
}

TEST(Vitals, CommandsNameWhatIsWrong) {
    VitalsApp app;
    app.ticks(1);
    EXPECT_NE(app.error_of("vitals.set nobody 1 1").find("there is no entity `nobody`"), std::string::npos);
    EXPECT_NE(app.error_of("assert.vitals ada 1 1").find("it has 100 stamina and 50 mana, expected 1 and 1"),
              std::string::npos);
    app.ok("vitals.set ada 500 500");
    app.ok("assert.vitals ada 100 50");
}

TEST(Vitals, AnInvalidConfigIsRefusedAtStartup) {
    engine_api::App app;
    app.insert_resource(VitalsConfig{.stamina_per_second = -1.0F});
    try {
        install_vitals(app);
        FAIL() << "expected a FatalError";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("stamina_per_second must be 0 or more, got -1"), std::string::npos);
    }
}

}  // namespace
}  // namespace retreat::modules_vitals
