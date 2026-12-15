#include "retreat_module_inventory/config.hpp"

#include <array>
#include <format>
#include <string>

namespace retreat::modules_inventory {

std::expected<void, gameplay_api::GameplayError> InventoryConfig::validate(
    const gameplay_api::ItemCatalog& catalog) const {
    const auto fail = [](std::string message) {
        return std::unexpected(gameplay_api::invalid_data(std::move(message)));
    };
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues = {&use_sound};
    if (const auto checked = gameplay_api::validate_cues(cues); !checked) {
        return std::unexpected(checked.error());
    }
    if (slots == 0) {
        return fail("slots must be at least 1");
    }
    gameplay_api::Inventory start(slots);
    for (const auto& [item, count] : loadout) {
        const gameplay_api::ItemDefinition* definition = catalog.get(item);
        if (definition == nullptr) {
            return fail(std::format("loadout: the catalog has no item `{}`", item.value));
        }
        if (start.add(*definition, count) != count || count == 0) {
            return fail(
                std::format("loadout: {} of `{}` does not fit (its max_count, or the slots)", count, item.value));
        }
    }
    return {};
}

gameplay_api::Inventory InventoryConfig::starting(const gameplay_api::ItemCatalog& catalog) const {
    gameplay_api::Inventory start(slots);
    for (const auto& [item, count] : loadout) {
        if (const gameplay_api::ItemDefinition* definition = catalog.get(item)) {
            start.add(*definition, count);
        }
    }
    return start;
}

}  // namespace retreat::modules_inventory
