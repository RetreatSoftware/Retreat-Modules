#include "retreat_gameplay_api/loot.hpp"

#include <algorithm>
#include <cstddef>
#include <format>

#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_pose.hpp"

namespace retreat::gameplay_api {

const LootTable* LootTables::table(std::string_view id) const {
    const auto found = std::ranges::find(tables, id, &LootTable::id);
    return found == tables.end() ? nullptr : &*found;
}

std::vector<std::string> LootTables::problems(const GridItemCatalog& catalog) const {
    std::vector<std::string> found;
    for (std::size_t index = 0; index < tables.size(); ++index) {
        const LootTable& entry = tables[index];
        const std::string name = "loot table `" + entry.id + "`";
        for (std::size_t earlier = 0; earlier < index; ++earlier) {
            if (tables[earlier].id == entry.id) {
                found.push_back(name + " is listed twice");
                break;
            }
        }
        if (entry.items.first > entry.items.second || entry.gold.first > entry.gold.second) {
            found.push_back(name + " has a minimum above its maximum");
        }
        for (const std::string& base : entry.bases) {
            if (catalog.base(base) == nullptr) {
                found.push_back(std::format("{} lists unknown item base `{}`", name, base));
            }
        }
        if (entry.gold.second > 0 && catalog.base(gold_base) == nullptr) {
            found.push_back(name + " gives gold but the gold base `" + gold_base + "` is not an item base");
        }
    }
    return found;
}

std::vector<GridItem> roll_loot(const GridItemCatalog& catalog, const LootTables& tables, const LootTable& table,
                                std::uint32_t item_level, Dice& dice) {
    std::vector<GridItem> items;
    const auto count = static_cast<std::uint32_t>(between(dice, table.items.first, table.items.second));
    std::vector<const ItemBase*> bases;
    if (table.bases.empty()) {
        for (const ItemBase& base : catalog.bases) {
            if (base.rollable) {
                bases.push_back(&base);
            }
        }
    } else {
        for (const std::string& id : table.bases) {
            if (const ItemBase* base = catalog.base(id)) {
                bases.push_back(base);
            }
        }
    }
    for (std::uint32_t index = 0; index < count && !bases.empty(); ++index) {
        const ItemBase& base = *bases[static_cast<std::size_t>(dice.below(bases.size()))];
        const ItemRarity* rarity = pick_rarity(catalog.rarities, dice);
        if (rarity == nullptr) {
            break;
        }
        items.push_back(roll_item(catalog, base, *rarity, item_level, dice));
    }
    const auto gold = static_cast<std::uint32_t>(between(dice, table.gold.first, table.gold.second));
    const ItemBase* base = catalog.base(tables.gold_base);
    if (gold > 0 && base != nullptr) {
        const std::string rarity = catalog.rarities.empty() ? std::string() : catalog.rarities.front().id;
        std::uint32_t left = gold;
        while (left > 0) {
            const std::uint32_t quantity = std::min(left, std::max(base->max_stack, 1U));
            left -= quantity;
            items.push_back(GridItem{.uid = {},
                                     .base = base->id,
                                     .rarity = rarity,
                                     .affixes = {},
                                     .level_requirement = 0,
                                     .quantity = quantity,
                                     .size = base->size});
        }
    }
    return items;
}

std::string loot_pile_entity_name(std::string_view name) {
    return "loot_" + std::string(name);
}

engine_api::Entity spawn_loot_pile(engine_api::World& world, std::string_view name, std::string_view title,
                                   LootLook look, float reach, Vec3 position, std::vector<GridItem> items) {
    // Not spawn_named: a retired pile may still hold the name.
    const engine_api::Entity pile = world.spawn();
    if (!world.set_name(pile, loot_pile_entity_name(name))) {
        throw engine_api::FatalError("a loot pile needs a name");
    }
    world.add<LootPile>(pile, LootPile{.title = std::string(title),
                                       .items = static_cast<std::uint32_t>(items.size()),
                                       .opened_by = std::nullopt,
                                       .reach = reach,
                                       .look = look});
    engine_api::NetPose pose;
    pose.translation = position;
    world.add<engine_api::NetPose>(pile, pose);
    world.add<LootPileContents>(pile, LootPileContents{.items = std::move(items)});
    return pile;
}

void set_loot_pile_contents(engine_api::World& world, engine_api::Entity pile, std::vector<GridItem> items) {
    const auto count = static_cast<std::uint32_t>(items.size());
    world.add<LootPileContents>(pile, LootPileContents{.items = std::move(items)});
    if (auto* shown = world.try_get<LootPile>(pile)) {
        shown->items = count;
    }
}

}  // namespace retreat::gameplay_api
