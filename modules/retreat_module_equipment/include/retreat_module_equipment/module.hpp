// Equipment (crawler plan, phase 2): every playing character's worn items, one per slot: head, chest, hands, legs,
// feet, main hand, off hand (decided with the user; a two-handed weapon takes the main hand and needs the off hand
// empty). An item goes only in a slot its base lists and only when the character's level reaches its requirement (the
// contract's check_equip).
//
// The equipment is the contract container `equipment/<character>` (layout Equipment: an item's place `x` is its slot
// index), opened with its saved items on the authoritative machine while the character plays; private to the owning
// player; saved in this module's record part `equipment` of `character/<id>` with every change. Unequipping is a move
// to the bag (the bag's drop).
//
// Commands: `equipment.put <uid> <slot index> <y> <0|1>` (the equipment's drop; a player request routed to the
// server). Test tools: `equipment.test_level <level>` and `equipment.test_level_up` set the character's CharacterLevel
// (not saved); clients may send them and a "Level (test)" panel shows only when EquipmentConfig::test_commands is on.
// Assertion: `assert.equipped <slot> <base|nothing>`.
//
// What the hands hold is public: where the game is decided, every playing character's ShownActions::main_hand and
// `shield` follow its main and off hand, so every machine draws its weapon stance; and ShownEquipment lists the base of
// every equipped item, so every machine draws what the character wears. The items themselves (rolls, uids) stay
// private. C++ has no change detection, so the shown state is derived from one walk of the items every tick (written
// only when it differs), after the tick's item moves.
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"

namespace retreat::modules_equipment {

// This module's record part (and id).
inline constexpr std::string_view equipment_record_part = "equipment";

// Switches of equipment (insert before installing the module to change).
struct EquipmentConfig {
    // The test level commands from clients and the test panel (off by default).
    bool test_commands = false;
    [[nodiscard]] bool operator==(const EquipmentConfig&) const = default;
};

inline constexpr const char* test_panel_id = "equipment_test";

// The equipment of `character`.
[[nodiscard]] gameplay_api::ItemContainer equipment_container(const gameplay_api::CharacterId& character);

// Adds equipment and the `equipment.*` commands.
void install_equipment(engine_api::App& app);

}  // namespace retreat::modules_equipment
