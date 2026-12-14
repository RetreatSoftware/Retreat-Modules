#include "retreat_gameplay_api/item_roll.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <vector>

namespace retreat::gameplay_api {

std::int64_t between(Dice& dice, std::int64_t min, std::int64_t max) {
    return min + static_cast<std::int64_t>(dice.below(static_cast<std::uint64_t>(max - min + 1)));
}

const ItemRarity* pick_rarity(std::span<const ItemRarity> rarities, Dice& dice) {
    std::uint64_t total = 0;
    for (const ItemRarity& rarity : rarities) {
        total += rarity.weight;
    }
    if (total == 0) {
        return nullptr;
    }
    std::uint64_t roll = dice.below(total);
    for (const ItemRarity& rarity : rarities) {
        if (roll < rarity.weight) {
            return &rarity;
        }
        roll -= rarity.weight;
    }
    return nullptr;
}

GridItem roll_item(const GridItemCatalog& catalog, const ItemBase& base, const ItemRarity& rarity,
                   std::uint32_t item_level, Dice& dice) {
    item_level = std::max(item_level, 1U);
    const auto count = static_cast<std::size_t>(between(dice, rarity.affixes.first, rarity.affixes.second));
    std::vector<std::string_view> pool(base.affix_pool.begin(), base.affix_pool.end());
    std::vector<RolledAffix> affixes;
    while (affixes.size() < count && !pool.empty()) {
        const auto index = static_cast<std::size_t>(dice.below(pool.size()));
        const std::string_view id = pool[index];
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(index));
        const ItemAffix* affix = catalog.affix(id);
        if (affix == nullptr) {
            continue;
        }
        const std::int64_t lift = std::int64_t{affix->per_level} * std::int64_t{item_level - 1};
        const std::int64_t value = between(dice, affix->min + lift, affix->max + lift);
        affixes.push_back(RolledAffix{.affix = affix->id, .value = static_cast<std::int32_t>(value)});
    }
    std::ranges::stable_sort(affixes, {}, &RolledAffix::affix);
    return GridItem{.uid = {},
                    .base = base.id,
                    .rarity = rarity.id,
                    .affixes = std::move(affixes),
                    .level_requirement = item_level,
                    .quantity = 1,
                    .size = base.size};
}

std::optional<GridItem> roll_random(const GridItemCatalog& catalog, std::uint32_t item_level, Dice& dice) {
    std::vector<const ItemBase*> bases;
    for (const ItemBase& base : catalog.bases) {
        if (base.rollable) {
            bases.push_back(&base);
        }
    }
    if (bases.empty()) {
        return std::nullopt;
    }
    const ItemBase& base = *bases[static_cast<std::size_t>(dice.below(bases.size()))];
    const ItemRarity* rarity = pick_rarity(catalog.rarities, dice);
    if (rarity == nullptr) {
        return std::nullopt;
    }
    return roll_item(catalog, base, *rarity, item_level, dice);
}

}  // namespace retreat::gameplay_api
