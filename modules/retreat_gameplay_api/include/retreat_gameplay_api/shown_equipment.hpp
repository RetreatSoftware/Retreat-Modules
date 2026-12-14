// What a character visibly wears, so every machine can draw its equipment (port of `shown_equipment.rs`). Items are
// private to their owner (NetPrivateTo); this is their small public projection: only the base of each equipped item,
// never its rolls.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/grid_item.hpp"

namespace retreat::gameplay_api {

// One filled slot.
struct WornItem {
    EquipSlot slot = EquipSlot::Head;
    // ItemBase::id.
    std::string base;
    static void net_fields(auto& self, auto&& field) {
        field("slot", self.slot);
        field("base", self.base);
    }
    [[nodiscard]] bool operator==(const WornItem&) const = default;
};

// On a playing character (shared, replicated to everyone who sees it, sent only when it changes). One writer:
// `equipment` (where the game is decided), from the character's equipment container. Readers: the character's looks
// (`character_visuals`).
struct ShownEquipment {
    // Every filled slot, in equip_slots order.
    std::vector<WornItem> worn;

    // The base worn in `slot`, if any. Points into `worn`.
    [[nodiscard]] std::optional<std::string_view> base_in(EquipSlot slot) const {
        for (const WornItem& item : worn) {
            if (item.slot == slot) {
                return item.base;
            }
        }
        return std::nullopt;
    }

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.shown_equipment"};
    static void net_fields(auto& self, auto&& field) {
        field("worn", self.worn);
    }
    [[nodiscard]] bool operator==(const ShownEquipment&) const = default;
};

}  // namespace retreat::gameplay_api
