// Replaces the Rust tests of crates/retreat_gameplay_api/src/item_roll.rs.
#include "retreat_gameplay_api/item_roll.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <vector>

namespace retreat::gameplay_api {
namespace {

// Returns the listed numbers in turn (each kept below `n`).
class Fixed final : public Dice {
public:
    explicit Fixed(std::vector<std::uint64_t> numbers) : numbers_(std::move(numbers)) {}
    std::uint64_t below(std::uint64_t n) override {
        const std::uint64_t value = numbers_[next_ % numbers_.size()] % n;
        ++next_;
        return value;
    }

private:
    std::vector<std::uint64_t> numbers_;
    std::size_t next_ = 0;
};

ItemAffix affix(const std::string& id) {
    return ItemAffix{.id = id, .text = "+{} " + id, .min = 1, .max = 3, .per_level = 2};
}

ItemRarity rarity(const std::string& id, std::uint32_t weight, std::pair<std::uint32_t, std::uint32_t> affixes) {
    return ItemRarity{.id = id, .name = id, .weight = weight, .affixes = affixes, .color = {1.0F, 1.0F, 1.0F}};
}

GridItemCatalog catalog() {
    ItemBase sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.size = UVec2{1, 3};
    sword.slots = {EquipSlot::MainHand};
    sword.max_stack = 1;
    sword.rollable = true;
    sword.affix_pool = {"strength", "speed"};
    GridItemCatalog data;
    data.bases = {sword};
    data.rarities = {rarity("common", 3, {0, 0}), rarity("rare", 1, {2, 2})};
    data.affixes = {affix("strength"), affix("speed")};
    return data;
}

TEST(ItemRoll, RarityFollowsTheWeights) {
    const GridItemCatalog data = catalog();
    const auto pick = [&data](std::uint64_t roll) {
        Fixed dice({roll});
        return pick_rarity(data.rarities, dice)->id;
    };
    EXPECT_EQ(pick(0), "common");
    EXPECT_EQ(pick(2), "common");
    EXPECT_EQ(pick(3), "rare");
}

TEST(ItemRoll, ARareItemRollsDifferentAffixesLiftedByItsLevel) {
    const GridItemCatalog data = catalog();
    Fixed dice({0, 0, 2, 0, 0});
    const GridItem item = roll_item(data, data.bases[0], data.rarities[1], 4, dice);
    EXPECT_EQ(item.level_requirement, 4U);
    EXPECT_EQ(item.size, (UVec2{1, 3}));
    ASSERT_EQ(item.affixes.size(), 2U);
    EXPECT_NE(item.affixes[0].affix, item.affixes[1].affix);
    for (const RolledAffix& rolled : item.affixes) {
        // 1..=3 lifted by 2 per level above 1: 7..=9.
        EXPECT_GE(rolled.value, 7) << rolled.affix;
        EXPECT_LE(rolled.value, 9) << rolled.affix;
    }
    Fixed ones({1});
    EXPECT_TRUE(roll_item(data, data.bases[0], data.rarities[0], 1, ones).affixes.empty());
}

}  // namespace
}  // namespace retreat::gameplay_api
