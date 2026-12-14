// Replaces the Rust tests of crates/retreat_gameplay_api/src/grid_item.rs.
#include "retreat_gameplay_api/grid_item.hpp"

#include <gtest/gtest.h>

namespace retreat::gameplay_api {
namespace {

ItemBase base(const std::string& id) {
    ItemBase item;
    item.id = id;
    item.name = id;
    item.size = UVec2{1, 2};
    item.slots = {EquipSlot::MainHand};
    item.max_stack = 1;
    item.rollable = true;
    item.affix_pool = {"strength"};
    item.color = {0.5F, 0.5F, 0.5F};
    return item;
}

GridItemCatalog catalog() {
    GridItemCatalog data;
    data.bases = {base("sword")};
    data.rarities = {
        ItemRarity{.id = "common", .name = "Common", .weight = 1, .affixes = {0, 1}, .color = {1.0F, 1.0F, 1.0F}}};
    data.affixes = {ItemAffix{.id = "strength", .text = "+{} strength", .min = 1, .max = 3, .per_level = 1}};
    return data;
}

std::string joined(const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        text += line + "\n";
    }
    return text;
}

TEST(GridItemCatalog, AValidCatalogHasNoProblemsAndAffixesDescribeTheirValue) {
    EXPECT_EQ(catalog().problems(), std::vector<std::string>{});
    EXPECT_EQ(catalog().affixes[0].describe(4), "+4 strength");
}

TEST(GridItemCatalog, ProblemsNameTheBadEntry) {
    GridItemCatalog bad = catalog();
    bad.bases.push_back(base("sword"));
    bad.bases[0].affix_pool.emplace_back("luck");
    bad.bases[0].two_handed = true;
    bad.bases[0].slots.clear();
    const std::string problems = joined(bad.problems());
    EXPECT_NE(problems.find("`sword` is used twice"), std::string::npos) << problems;
    EXPECT_NE(problems.find("unknown affix `luck`"), std::string::npos) << problems;
    EXPECT_NE(problems.find("two-handed but cannot go in the main hand"), std::string::npos) << problems;
}

TEST(EquipSlot, SlotsHaveFixedIndexes) {
    for (const EquipSlot slot : equip_slots) {
        EXPECT_EQ(equip_slot_from_index(equip_slot_index(slot)), slot);
    }
    EXPECT_EQ(equip_slot_from_index(7), std::nullopt);
}

}  // namespace
}  // namespace retreat::gameplay_api
