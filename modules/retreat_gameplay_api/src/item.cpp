#include "retreat_gameplay_api/item.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace retreat::gameplay_api {

std::expected<void, GameplayError> ItemCatalog::validate() const {
    for (std::size_t index = 0; index < items.size(); ++index) {
        const ItemDefinition& item = items[index];
        const std::string& id = item.id.value;
        if (id.empty() || id.find_first_of(" \t\n\r\f\v") != std::string::npos) {
            return std::unexpected(invalid_data(std::format("item id `{}` must be one word", id)));
        }
        if (item.max_count == 0) {
            return std::unexpected(invalid_data(std::format("item `{}`: max_count must be at least 1", id)));
        }
        const auto repeats = [&item](const ItemDefinition& other) {
            return other.id == item.id || (other.kind == item.kind && item.kind.kind != ItemKind::Kind::Heal);
        };
        if (std::any_of(items.begin(), items.begin() + static_cast<std::ptrdiff_t>(index), repeats)) {
            return std::unexpected(invalid_data(
                std::format("item `{}` repeats an id, or a weapon or ammunition another item already is", id)));
        }
    }
    return {};
}

namespace {
template <class Match>
const ItemDefinition* find_item(const std::vector<ItemDefinition>& items, Match match) {
    const auto found = std::ranges::find_if(items, match);
    return found == items.end() ? nullptr : &*found;
}
}  // namespace

const ItemDefinition* ItemCatalog::get(const ItemId& id) const {
    return find_item(items, [&id](const ItemDefinition& item) { return item.id == id; });
}

const ItemDefinition* ItemCatalog::ammo_for(WeaponKind weapon) const {
    return find_item(items, [weapon](const ItemDefinition& item) { return item.kind == ItemKind::ammo(weapon); });
}

const ItemDefinition* ItemCatalog::weapon_item(WeaponKind weapon) const {
    return find_item(items, [weapon](const ItemDefinition& item) { return item.kind == ItemKind::weapon_of(weapon); });
}

std::uint32_t Inventory::count(const ItemId& item) const {
    const auto found = std::ranges::find(stacks_, item, &ItemStack::item);
    return found == stacks_.end() ? 0 : found->count;
}

std::uint32_t Inventory::room_for(const ItemDefinition& item) const {
    const std::uint32_t held = count(item.id);
    if (held == 0 && stacks_.size() >= slots_) {
        return 0;
    }
    return item.max_count > held ? item.max_count - held : 0;
}

std::uint32_t Inventory::add(const ItemDefinition& item, std::uint32_t count) {
    const std::uint32_t added = std::min(count, room_for(item));
    if (added == 0) {
        return 0;
    }
    const auto found = std::ranges::find(stacks_, item.id, &ItemStack::item);
    if (found == stacks_.end()) {
        stacks_.push_back(ItemStack{.item = item.id, .count = added});
    } else {
        found->count += added;
    }
    return added;
}

std::uint32_t Inventory::take(const ItemId& item, std::uint32_t count) {
    const std::uint32_t taken = std::min(count, this->count(item));
    for (ItemStack& stack : stacks_) {
        if (stack.item == item) {
            stack.count -= taken;
        }
    }
    std::erase_if(stacks_, [](const ItemStack& stack) { return stack.count == 0; });
    return taken;
}

std::vector<ItemStack> Inventory::clear() {
    return std::exchange(stacks_, {});
}

bool owns_weapon(const Inventory* inventory, const ItemCatalog& catalog, WeaponKind weapon) {
    const ItemDefinition* item = catalog.weapon_item(weapon);
    if (inventory == nullptr || item == nullptr) {
        return true;
    }
    return inventory->count(item->id) > 0;
}

std::optional<std::uint32_t> reserve_of(const Inventory* inventory, const ItemCatalog& catalog, WeaponKind weapon) {
    const ItemDefinition* item = catalog.ammo_for(weapon);
    if (inventory == nullptr || item == nullptr) {
        return std::nullopt;
    }
    return inventory->count(item->id);
}

std::uint32_t AmmoSource::take(std::uint32_t wanted) {
    const ItemDefinition* item = catalog->ammo_for(weapon);
    if (inventory == nullptr || item == nullptr) {
        return wanted;
    }
    return inventory->take(item->id, wanted);
}

}  // namespace retreat::gameplay_api
