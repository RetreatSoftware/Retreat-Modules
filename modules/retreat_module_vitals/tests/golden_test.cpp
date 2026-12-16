// The C++ vitals against the Rust build: `migration/reference/vitals.json` holds the thousandths per tick for many
// rates and tick lengths and 80 sequences of spending, new maximums and regeneration, as the frozen Rust module
// produced them.
#include <gtest/gtest.h>

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>

#include "reference_golden.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_module_vitals/module.hpp"
#include "retreat_module_vitals/regen.hpp"

namespace retreat::modules_vitals {
namespace {

using Json = nlohmann::ordered_json;
using gameplay_api::Vitals;

Json golden() {
    return golden::load("vitals.json");
}

// [stamina_milli, stamina_max, mana_milli, mana_max, stamina_rest_ticks]
Json state_of(const Vitals& vitals) {
    return Json::array(
        {vitals.stamina_milli, vitals.stamina_max, vitals.mana_milli, vitals.mana_max, vitals.stamina_rest_ticks});
}

// The recorded configuration is the module's default.
TEST(VitalsGolden, TheDefaultConfigMatchesRust) {
    const Json reference = golden();
    const Json& config = reference.at("config");
    const VitalsConfig defaults;
    EXPECT_EQ(defaults.base_stamina, config.at("base_stamina").get<std::uint32_t>());
    EXPECT_EQ(defaults.base_mana, config.at("base_mana").get<std::uint32_t>());
    EXPECT_EQ(defaults.stamina_per_second, config.at("stamina_per_second").get<float>());
    EXPECT_EQ(defaults.mana_per_second, config.at("mana_per_second").get<float>());
}

TEST(VitalsGolden, MilliPerTickMatchesRust) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& config = reference.at("config");
    const auto tick_ns = static_cast<std::int64_t>(config.at("tick_micros").get<std::int64_t>()) * 1000;
    EXPECT_EQ(milli_per_tick(config.at("stamina_per_second").get<float>(), tick_ns),
              config.at("stamina_milli_per_tick").get<std::uint32_t>());
    EXPECT_EQ(milli_per_tick(config.at("mana_per_second").get<float>(), tick_ns),
              config.at("mana_milli_per_tick").get<std::uint32_t>());
    std::size_t checked = 0;
    for (const Json& row : reference.at("milli_per_tick")) {
        const std::int64_t micros = row.at("tick_micros").get<std::int64_t>();
        EXPECT_EQ(milli_per_tick(row.at("per_second").get<float>(), micros * 1000),
                  row.at("milli").get<std::uint32_t>())
            << row.dump();
        ++checked;
    }
    EXPECT_EQ(checked, 33U);
}

TEST(VitalsGolden, SequencesOfSpendingAndRegenerationMatchRust) {
    const Json reference = golden();
    const Json& config = reference.at("config");
    const auto stamina_rate = config.at("stamina_milli_per_tick").get<std::uint32_t>();
    const auto mana_rate = config.at("mana_milli_per_tick").get<std::uint32_t>();
    std::size_t steps = 0;
    for (const Json& sequence : reference.at("sequences")) {
        const Json& start = sequence.at("start");
        Vitals vitals = Vitals::full(start.at(1).get<std::uint32_t>(), start.at(3).get<std::uint32_t>());
        ASSERT_EQ(state_of(vitals), start) << "case " << sequence.at("case");
        for (const Json& step : sequence.at("ops")) {
            const Json& op = step.at(0);
            const std::string name = op.at(0).get<std::string>();
            Json result = nullptr;
            if (name == "try_spend_stamina") {
                result = vitals.try_spend_stamina(op.at(1).get<std::uint32_t>(), op.at(2).get<std::uint32_t>());
            } else if (name == "drain_stamina") {
                result = vitals.drain_stamina(op.at(1).get<std::uint32_t>(), op.at(2).get<std::uint32_t>());
            } else if (name == "try_spend_mana") {
                result = vitals.try_spend_mana(op.at(1).get<std::uint32_t>());
            } else if (name == "set_maximums") {
                vitals.set_maximums(op.at(1).get<std::uint32_t>(), op.at(2).get<std::uint32_t>());
            } else if (name == "regenerate_ticks") {
                for (std::uint32_t tick = 0; tick < op.at(1).get<std::uint32_t>(); ++tick) {
                    regenerate(vitals, stamina_rate, mana_rate);
                }
            } else {
                FAIL() << "unknown op " << name;
            }
            EXPECT_EQ(result, step.at(1)) << "case " << sequence.at("case") << " " << op.dump();
            EXPECT_EQ(state_of(vitals), step.at(2)) << "case " << sequence.at("case") << " " << op.dump();
            ++steps;
        }
    }
    EXPECT_EQ(steps, 80U * 40U);
}

}  // namespace
}  // namespace retreat::modules_vitals
