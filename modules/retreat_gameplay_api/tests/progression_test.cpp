// Replaces the tests of `progression.rs`.
#include "retreat_gameplay_api/progression.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace retreat::gameplay_api {
namespace {

using Ids = std::vector<std::string>;

AbilityDef test_ability(const std::string& id) {
    return AbilityDef{
        .id = id, .name = id, .mana = 0, .stamina = 10, .cooldown_seconds = 5.0F, .effect = AbilityEffect::heal(5)};
}

AbilityCatalog test_abilities() {
    return AbilityCatalog{.abilities = {test_ability("cleave"), test_ability("rally"), test_ability("storm")}};
}

ClassDef test_class() {
    return ClassDef{.id = "warrior",
                    .name = "Warrior",
                    .per_level = Stats{1, 0, 0, 1},
                    .abilities = {ClassAbility{.level = 15, .ability = "rally", .enabled = true},
                                  ClassAbility{.level = 10, .ability = "cleave", .enabled = true},
                                  ClassAbility{.level = 30, .ability = "storm", .enabled = false}}};
}

TEST(Progression, AbilitiesUnlockByLevelAndDisabledOnesNever) {
    EXPECT_TRUE(unlocked_abilities(test_class(), 9).empty());
    EXPECT_EQ(unlocked_abilities(test_class(), 10), (Ids{"cleave"}));
    EXPECT_EQ(unlocked_abilities(test_class(), 60), (Ids{"cleave", "rally"}));
}

TEST(Progression, ClassDataProblemsNameWhatIsWrong) {
    const ClassCatalog catalog{.choose_at_level = 10, .classes = {test_class()}};
    EXPECT_TRUE(catalog.problems(test_abilities()).empty());
    ClassCatalog bad = catalog;
    bad.classes[0].abilities[0].ability = "nothing";
    bad.classes[0].abilities[1].level = 5;
    std::string problems;
    for (const std::string& problem : bad.problems(test_abilities())) {
        problems += problem + "\n";
    }
    EXPECT_NE(problems.find("unknown ability `nothing`"), std::string::npos) << problems;
    EXPECT_NE(problems.find("before a class is chosen"), std::string::npos) << problems;
}

}  // namespace
}  // namespace retreat::gameplay_api
