// The combo against the frozen Rust build: `migration/reference/timing.json` holds `melee_step_timing` (150 timelines)
// and `melee_next_step` (22 cases). Native only (it reads this repository's files).
#include <gtest/gtest.h>

#include <fstream>
#include <nlohmann/json.hpp>

#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_melee/combo.hpp"

namespace retreat::modules_melee {
namespace {

using Json = nlohmann::ordered_json;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/timing.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

std::uint32_t number(const Json& object, const char* key) {
    return object.at(key).get<std::uint32_t>();
}

TEST(MeleeGolden, EveryStepTimingMatchesTheRustBuild) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& cases = reference.at("melee_step_timing");
    ASSERT_EQ(cases.size(), 150U);
    for (const Json& expected : cases) {
        MeleeCombo combo;
        combo.chained_windup_percent = number(expected, "chained_windup_percent");
        combo.final_recover_percent = number(expected, "final_recover_percent");
        combo.finisher_damage_percent = number(expected, "finisher_damage_percent");
        const StepTiming timing =
            step_timing(combo, number(expected, "steps"), number(expected, "index"), number(expected, "opening_windup"),
                        number(expected, "attack_ticks"), number(expected, "window_ticks"));
        const Json& out = expected.at("out");
        EXPECT_EQ(timing.windup, number(out, "windup")) << expected.dump();
        EXPECT_EQ(timing.chain_at, number(out, "chain_at")) << expected.dump();
        EXPECT_EQ(timing.window_end, number(out, "window_end")) << expected.dump();
        EXPECT_EQ(timing.ends_at, number(out, "ends_at")) << expected.dump();
        EXPECT_EQ(timing.damage_percent, number(out, "damage_percent")) << expected.dump();
    }
}

// The first recorded timelines are the default combo's.
TEST(MeleeGolden, TheDefaultComboMatchesTheRustBuild) {
    const Json reference = golden();
    const Json& first = reference.at("melee_step_timing").at(0);
    const MeleeCombo combo;
    EXPECT_EQ(combo.chained_windup_percent, number(first, "chained_windup_percent"));
    EXPECT_EQ(combo.final_recover_percent, number(first, "final_recover_percent"));
    EXPECT_EQ(combo.finisher_damage_percent, number(first, "finisher_damage_percent"));
    EXPECT_EQ(gameplay_api::ticks_from_seconds(combo.window_seconds, engine_api::DurationNs{15'625'000}),
              number(first, "window_ticks"));
}

TEST(MeleeGolden, EveryNextStepMatchesTheRustBuild) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& cases = reference.at("melee_next_step");
    ASSERT_EQ(cases.size(), 22U);
    for (const Json& expected : cases) {
        std::optional<ComboProgress> progress;
        if (!expected.at("progress").is_null()) {
            const Json& given = expected.at("progress");
            progress = ComboProgress{.step = number(given, "step"),
                                     .steps = number(given, "steps"),
                                     .elapsed = number(given, "elapsed"),
                                     .chain_at = number(given, "chain_at"),
                                     .window_end = number(given, "window_end"),
                                     .ends_at = number(given, "ends_at")};
        }
        const auto next = next_step(progress);
        if (expected.at("next").is_null()) {
            EXPECT_FALSE(next.has_value()) << expected.dump();
        } else {
            EXPECT_EQ(next, std::optional<std::uint32_t>(number(expected, "next"))) << expected.dump();
        }
    }
}

}  // namespace
}  // namespace retreat::modules_melee
