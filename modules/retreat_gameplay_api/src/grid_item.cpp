#include "retreat_gameplay_api/grid_item.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace retreat::gameplay_api {

bool is_word(std::string_view id) {
    return !id.empty() &&
           std::ranges::all_of(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

std::string item_entity_name(ItemUid uid) {
    return "item_" + std::to_string(uid.value);
}

std::uint32_t equip_slot_index(EquipSlot slot) {
    return static_cast<std::uint32_t>(std::ranges::find(equip_slots, slot) - equip_slots.begin());
}

std::optional<EquipSlot> equip_slot_from_index(std::uint32_t index) {
    if (index >= equip_slots.size()) {
        return std::nullopt;
    }
    return equip_slots[index];
}

std::string_view label(EquipSlot slot) {
    switch (slot) {
        case EquipSlot::Head:
            return "Head";
        case EquipSlot::Chest:
            return "Chest";
        case EquipSlot::Hands:
            return "Hands";
        case EquipSlot::Legs:
            return "Legs";
        case EquipSlot::Feet:
            return "Feet";
        case EquipSlot::MainHand:
            return "Main hand";
        case EquipSlot::OffHand:
            return "Off hand";
    }
    return "";
}

bool is_melee(WeaponStyle style) {
    return style == WeaponStyle::OneHanded || style == WeaponStyle::TwoHanded;
}

std::string_view label(WeaponStyle style) {
    switch (style) {
        case WeaponStyle::OneHanded:
            return "One-handed";
        case WeaponStyle::TwoHanded:
            return "Two-handed";
        case WeaponStyle::Bow:
            return "Bow";
        case WeaponStyle::Staff:
            return "Staff";
    }
    return "";
}

std::string ItemAffix::describe(std::int32_t value) const {
    std::string result = text;
    const std::size_t at = result.find("{}");
    if (at != std::string::npos) {
        result.replace(at, 2, std::to_string(value));
    }
    return result;
}

const ItemBase* GridItemCatalog::base(std::string_view id) const {
    const auto found = std::ranges::find(bases, id, &ItemBase::id);
    return found == bases.end() ? nullptr : &*found;
}

const ItemRarity* GridItemCatalog::rarity(std::string_view id) const {
    const auto found = std::ranges::find(rarities, id, &ItemRarity::id);
    return found == rarities.end() ? nullptr : &*found;
}

const ItemAffix* GridItemCatalog::affix(std::string_view id) const {
    const auto found = std::ranges::find(affixes, id, &ItemAffix::id);
    return found == affixes.end() ? nullptr : &*found;
}

std::vector<std::string> GridItemCatalog::problems() const {
    std::vector<std::string> found;
    const auto check_ids = [&found](std::string_view kind, const auto& entries) {
        for (std::size_t index = 0; index < entries.size(); ++index) {
            const std::string& id = entries[index].id;
            if (!is_word(id)) {
                found.push_back(std::string(kind) + " id `" + id + "` must be lowercase letters, digits and `_`");
            }
            for (std::size_t earlier = 0; earlier < index; ++earlier) {
                if (entries[earlier].id == id) {
                    found.push_back(std::string(kind) + " id `" + id + "` is used twice");
                    break;
                }
            }
        }
    };
    check_ids("item base", bases);
    check_ids("rarity", rarities);
    check_ids("affix", affixes);
    for (const ItemBase& item : bases) {
        const std::string name = "item base `" + item.id + "`";
        const bool main_hand = std::ranges::find(item.slots, EquipSlot::MainHand) != item.slots.end();
        const bool off_hand = std::ranges::find(item.slots, EquipSlot::OffHand) != item.slots.end();
        if (item.size.x == 0 || item.size.y == 0) {
            found.push_back(name + " has an empty size");
        }
        if (item.max_stack == 0) {
            found.push_back(name + " has max_stack 0; use 1");
        }
        if (item.two_handed && !main_hand) {
            found.push_back(name + " is two-handed but cannot go in the main hand");
        }
        if (item.weapon) {
            const WeaponProfile& weapon = *item.weapon;
            if (!main_hand) {
                found.push_back(name + " is a weapon but cannot go in the main hand");
            }
            if (weapon.style == WeaponStyle::TwoHanded && !item.two_handed) {
                found.push_back(name + " is a two-handed weapon, so set two_handed");
            }
            if (weapon.style == WeaponStyle::OneHanded && item.two_handed) {
                found.push_back(name + " is a one-handed weapon but two_handed is set");
            }
            if (!(std::isfinite(weapon.attack_seconds) && weapon.attack_seconds > 0.0F) ||
                !(std::isfinite(weapon.reach) && weapon.reach > 0.0F)) {
                found.push_back(name + " needs attack_seconds and reach above 0");
            }
        }
        if (item.shield && !off_hand) {
            found.push_back(name + " is a shield but cannot go in the off hand");
        }
        for (const std::string& listed : item.affix_pool) {
            if (affix(listed) == nullptr) {
                found.push_back(std::format("{} lists unknown affix `{}`", name, listed));
            }
        }
    }
    if (!bases.empty() && rarities.empty()) {
        found.emplace_back("there are item bases but no rarity");
    }
    for (const ItemRarity& tier : rarities) {
        if (tier.affixes.first > tier.affixes.second) {
            found.push_back("rarity `" + tier.id + "` rolls at least " + std::to_string(tier.affixes.first) +
                            " affixes but at most " + std::to_string(tier.affixes.second));
        }
    }
    if (!rarities.empty() && std::ranges::all_of(rarities, [](const ItemRarity& tier) { return tier.weight == 0; })) {
        found.emplace_back("every rarity has weight 0, so none can be rolled");
    }
    for (const ItemAffix& entry : affixes) {
        if (entry.min > entry.max) {
            found.push_back("affix `" + entry.id + "` has min " + std::to_string(entry.min) + " above max " +
                            std::to_string(entry.max));
        }
        if (entry.text.find("{}") == std::string::npos) {
            found.push_back("affix `" + entry.id + "` text has no `{}` for its number");
        }
    }
    return found;
}

}  // namespace retreat::gameplay_api
