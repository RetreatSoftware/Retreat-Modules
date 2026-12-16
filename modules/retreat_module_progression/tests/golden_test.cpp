// The C++ progression against the Rust build: `migration/reference/progression.json` holds what the frozen Rust
// module and contract computed (experience curve, levels, derived stats, gear stats, unlocked abilities, ability
// cooldowns). `split_xp` and `tier_strength_and_scaled` belong to the monsters module (its golden_test.cpp).
#include <gtest/gtest.h>

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "reference_golden.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_module_progression/config.hpp"
#include "retreat_module_progression/xp.hpp"

namespace retreat::modules_progression {
namespace {

using Json = nlohmann::ordered_json;
using gameplay_api::Stats;

Json golden() {
    return golden::load("progression.json");
}

// [strength, agility, intelligence, vitality]
Stats stats_of(const Json& array) {
    return {array.at(0).get<std::int32_t>(), array.at(1).get<std::int32_t>(), array.at(2).get<std::int32_t>(),
            array.at(3).get<std::int32_t>()};
}

gameplay_api::CharacterProgress progress_of(const Json& state) {
    return gameplay_api::CharacterProgress{.level = state.at("level").get<std::uint32_t>(),
                                           .xp = state.at("xp").get<std::uint32_t>(),
                                           .xp_to_next = state.at("xp_to_next").get<std::uint32_t>()};
}

TEST(ProgressionGolden, TheCurveMatchesRust) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    for (const Json& row : reference.at("xp_needed")) {
        const XpCurve curve{.first = row.at("first").get<std::uint32_t>(),
                            .per_level = row.at("per_level").get<std::uint32_t>()};
        const Json& needed = row.at("needed_levels_0_to_61");
        for (std::uint32_t level = 0; level < needed.size(); ++level) {
            EXPECT_EQ(curve.needed(level), needed.at(level).get<std::uint32_t>()) << "level " << level;
        }
    }
}

TEST(ProgressionGolden, GainingExperienceMatchesRust) {
    const Json reference = golden();
    std::size_t steps = 0;
    for (const Json& sequence : reference.at("gain_xp")) {
        const XpCurve curve{.first = sequence.at("first").get<std::uint32_t>(),
                            .per_level = sequence.at("per_level").get<std::uint32_t>()};
        const auto max_level = sequence.at("max_level").get<std::uint32_t>();
        gameplay_api::CharacterProgress progress = progress_of(sequence.at("start"));
        for (const Json& step : sequence.at("steps")) {
            const std::uint32_t gained = gain_xp(progress, step.at("amount").get<std::uint32_t>(), curve, max_level);
            EXPECT_EQ(gained, step.at("gained").get<std::uint32_t>()) << step.dump();
            EXPECT_EQ(progress, progress_of(step.at("after"))) << step.dump();
            ++steps;
        }
    }
    EXPECT_GT(steps, 0U);
}

gameplay_api::StatRules rules_of(const Json& row) {
    return gameplay_api::StatRules{.base = stats_of(row.at("base")),
                                   .per_level = stats_of(row.at("per_level")),
                                   .base_health = row.at("base_health").get<std::uint32_t>(),
                                   .health_per_vitality = row.at("health_per_vitality").get<std::uint32_t>(),
                                   .base_stamina = row.at("base_stamina").get<std::uint32_t>(),
                                   .stamina_per_agility = row.at("stamina_per_agility").get<std::uint32_t>(),
                                   .base_mana = row.at("base_mana").get<std::uint32_t>(),
                                   .mana_per_intelligence = row.at("mana_per_intelligence").get<std::uint32_t>(),
                                   .power_percent_per_point = row.at("power_percent_per_point").get<std::uint32_t>()};
}

// The first recorded curve and rules are the module's defaults.
TEST(ProgressionGolden, TheDefaultCurveAndStatRulesMatchRust) {
    const Json reference = golden();
    const ProgressionConfig config;
    EXPECT_EQ(config.curve.first, reference.at("xp_needed").at(0).at("first").get<std::uint32_t>());
    EXPECT_EQ(config.curve.per_level, reference.at("xp_needed").at(0).at("per_level").get<std::uint32_t>());
    EXPECT_EQ(config.stat_rules, rules_of(reference.at("stat_rules").at(0)));
}

TEST(ProgressionGolden, DerivedStatsMatchRust) {
    const Json reference = golden();
    const Json& all_rules = reference.at("stat_rules");
    for (const Json& row : reference.at("derive_stats")) {
        const gameplay_api::StatRules rules = rules_of(all_rules.at(row.at("rules").get<std::size_t>()));
        const gameplay_api::CharacterStats derived =
            gameplay_api::derive_stats(rules, row.at("level").get<std::uint32_t>(), stats_of(row.at("class_per_level")),
                                       stats_of(row.at("gear")), stats_of(row.at("buffs")));
        EXPECT_EQ(derived.stats, stats_of(row.at("stats"))) << row.dump();
        EXPECT_EQ(derived.stats.describe(), row.at("describe").get<std::string>());
        EXPECT_EQ(derived.max_health, row.at("max_health").get<std::uint32_t>()) << row.dump();
        EXPECT_EQ(derived.max_stamina, row.at("max_stamina").get<std::uint32_t>()) << row.dump();
        EXPECT_EQ(derived.max_mana, row.at("max_mana").get<std::uint32_t>()) << row.dump();
        EXPECT_EQ(derived.melee_power, row.at("melee").get<std::uint32_t>()) << row.dump();
        EXPECT_EQ(derived.ranged_power, row.at("ranged").get<std::uint32_t>()) << row.dump();
        EXPECT_EQ(derived.spell_power, row.at("spell").get<std::uint32_t>()) << row.dump();
    }
}

TEST(ProgressionGolden, GearStatsMatchRust) {
    const Json reference = golden();
    for (const Json& row : reference.at("gear_stats")) {
        std::vector<gameplay_api::GridItem> items;
        for (const Json& item : row.at("items")) {
            gameplay_api::GridItem made{.uid = {.value = item.at("uid").get<std::uint64_t>()},
                                        .base = item.at("base").get<std::string>(),
                                        .rarity = item.at("rarity").get<std::string>(),
                                        .affixes = {},
                                        .level_requirement = item.at("level").get<std::uint32_t>(),
                                        .quantity = item.at("quantity").get<std::uint32_t>(),
                                        .size = coresdk_math::UVec2{item.at("size").at(0).get<std::uint32_t>(),
                                                                    item.at("size").at(1).get<std::uint32_t>()}};
            for (const Json& affix : item.at("affixes")) {
                made.affixes.push_back(
                    {.affix = affix.at(0).get<std::string>(), .value = affix.at(1).get<std::int32_t>()});
            }
            items.push_back(std::move(made));
        }
        EXPECT_EQ(gameplay_api::gear_stats(items), stats_of(row.at("gear_stats"))) << row.dump();
    }
}

TEST(ProgressionGolden, UnlockedAbilitiesMatchRust) {
    const Json reference = golden();
    gameplay_api::ClassDef class_def{.id = "golden"};
    for (const Json& ability : reference.at("class_abilities")) {
        class_def.abilities.push_back({.level = ability.at(0).get<std::uint32_t>(),
                                       .ability = ability.at(1).get<std::string>(),
                                       .enabled = ability.at(2).get<bool>()});
    }
    for (const Json& row : reference.at("unlocked_abilities")) {
        const std::vector<std::string> expected = row.at("abilities").get<std::vector<std::string>>();
        EXPECT_EQ(gameplay_api::unlocked_abilities(class_def, row.at("level").get<std::uint32_t>()), expected)
            << row.dump();
    }
}

TEST(ProgressionGolden, AbilityCooldownsMatchRust) {
    const Json reference = golden();
    std::size_t steps = 0;
    for (const Json& sequence : reference.at("ability_cooldowns")) {
        gameplay_api::AbilityCooldowns cooldowns;
        for (const Json& step : sequence.at("ops")) {
            const Json& op = step.at("op");
            if (op.at(0).get<std::string>() == "start") {
                cooldowns.start(op.at(1).get<std::string>(), op.at(2).get<std::uint32_t>());
            } else {
                cooldowns.advance();
            }
            Json state = Json::array();
            for (const auto& [id, ticks] : cooldowns.cooldowns) {
                state.push_back(Json::array({id, ticks}));
            }
            EXPECT_EQ(state, step.at("cooldowns")) << "case " << sequence.at("case") << ": " << step.dump();
            ++steps;
        }
    }
    EXPECT_GT(steps, 0U);
}

}  // namespace
}  // namespace retreat::modules_progression
