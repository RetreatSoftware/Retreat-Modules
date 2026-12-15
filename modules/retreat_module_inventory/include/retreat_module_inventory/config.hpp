// The module's numbers (port of config.rs). A game changes them by inserting the resource before installing.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <utility>
#include <vector>

#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_inventory {

struct InventoryConfig {
    // Most different items a player carries.
    std::uint32_t slots = 4;
    // What every new life starts with, in this order.
    std::vector<std::pair<gameplay_api::ItemId, std::uint32_t>> loadout;
    // Heard when an item is used, where its user is.
    std::optional<gameplay_api::SoundCue> use_sound;

    // What is wrong, naming the field and the item.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate(
        const gameplay_api::ItemCatalog& catalog) const;
    // The inventory of a new life.
    [[nodiscard]] gameplay_api::Inventory starting(const gameplay_api::ItemCatalog& catalog) const;
};

}  // namespace retreat::modules_inventory
