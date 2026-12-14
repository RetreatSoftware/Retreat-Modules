// Replaces the Rust tests of crates/retreat_gameplay_api/src/loot.rs.
#include "retreat_gameplay_api/loot.hpp"

#include <gtest/gtest.h>

#include <vector>

namespace retreat::gameplay_api {
namespace {

class Counting final : public Dice {
public:
    std::uint64_t below(std::uint64_t n) override {
        ++count_;
        return count_ % n;
    }

private:
    std::uint64_t count_ = 0;
};

GridItemCatalog catalog() {
    ItemBase sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.size = UVec2{1, 3};
    sword.max_stack = 1;
    sword.rollable = true;
    ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = UVec2{1, 1};
    gold.max_stack = 100;
    GridItemCatalog data;
    data.bases = {sword, gold};
    data.rarities = {
        ItemRarity{.id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    return data;
}

TEST(Loot, ATableRollsItsItemsAndGoldInStacks) {
    const LootTables tables{.tables = {LootTable{.id = "rats", .items = {2, 2}, .gold = {250, 250}, .bases = {}}},
                            .gold_base = "gold"};
    EXPECT_TRUE(tables.problems(catalog()).empty());
    Counting dice;
    const std::vector<GridItem> items = roll_loot(catalog(), tables, tables.tables[0], 3, dice);
    std::vector<GridItem> swords;
    std::vector<std::uint32_t> gold;
    for (const GridItem& item : items) {
        if (item.base == "sword") {
            swords.push_back(item);
        } else if (item.base == "gold") {
            gold.push_back(item.quantity);
        }
    }
    ASSERT_EQ(swords.size(), 2U);
    EXPECT_EQ(swords[0].level_requirement, 3U);
    EXPECT_EQ(gold, (std::vector<std::uint32_t>{100, 100, 50}));
}

TEST(Loot, TableProblemsNameUnknownBases) {
    const LootTables tables{.tables = {LootTable{.id = "bad", .items = {1, 0}, .gold = {0, 0}, .bases = {"axe"}}},
                            .gold_base = "gold"};
    std::string problems;
    for (const std::string& problem : tables.problems(catalog())) {
        problems += problem + "\n";
    }
    EXPECT_NE(problems.find("unknown item base `axe`"), std::string::npos) << problems;
    EXPECT_NE(problems.find("minimum above its maximum"), std::string::npos) << problems;
}

}  // namespace
}  // namespace retreat::gameplay_api
