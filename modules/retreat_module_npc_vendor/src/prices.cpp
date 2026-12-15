// Prices from item value (pure; port of `item_value`, `buy_price` and `sell_price` of the Rust module).
#include <algorithm>
#include <cstdint>
#include <optional>

#include "retreat_module_npc_vendor/module.hpp"

namespace retreat::modules_npc_vendor {

std::optional<std::uint64_t> item_value(const NpcVendorConfig& config, const gameplay_api::GridItem& item) {
    if (item.base == config.gold_base) {
        return std::nullopt;
    }
    const auto base =
        std::ranges::find_if(config.base_values, [&item](const auto& entry) { return entry.first == item.base; });
    if (base == config.base_values.end()) {
        return std::nullopt;
    }
    const auto rarity =
        std::ranges::find_if(config.rarity_percent, [&item](const auto& entry) { return entry.first == item.rarity; });
    const std::uint64_t rarity_percent = rarity == config.rarity_percent.end() ? 100 : rarity->second;
    const std::uint64_t affix_percent = 100 + config.affix_percent * item.affixes.size();
    const std::uint64_t quantity = std::max<std::uint32_t>(item.quantity, 1);
    return base->second * rarity_percent / 100 * affix_percent / 100 * quantity;
}

std::optional<std::uint64_t> buy_price(const NpcVendorConfig& config, const gameplay_api::GridItem& item) {
    const auto value = item_value(config, item);
    if (!value) {
        return std::nullopt;
    }
    return *value * config.buy_percent / 100;
}

std::optional<std::uint64_t> sell_price(const NpcVendorConfig& config, const gameplay_api::GridItem& item) {
    const auto value = item_value(config, item);
    if (!value) {
        return std::nullopt;
    }
    return *value * config.sell_percent / 100;
}

}  // namespace retreat::modules_npc_vendor
