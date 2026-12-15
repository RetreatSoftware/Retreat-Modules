// Helpers for the tests of the combat modules (melee, ranged, abilities and the like): not used by game code. They put
// what the Rust tests built by hand into a World: a character that wields an equipped item, and a stand-in caster.
#pragma once

#include <string>
#include <string_view>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::combat_kit::testing {

// Equips item base `base_id` of the catalog in `slot` of `character`'s equipment container (made on first use), private
// to `player`. The item's uid is the slot's index plus one, so two slots never clash.
inline void equip(engine_api::World& world, const gameplay_api::CharacterId& character, gameplay_api::PlayerId player,
                  std::string_view base_id, gameplay_api::EquipSlot slot) {
    using namespace gameplay_api;  // NOLINT(google-build-using-namespace): test helper
    const ContainerId equipment = container_id(ContainerKind::Equipment, character);
    if (!container_of(world, equipment)) {
        spawn_container(world,
                        ItemContainer{.id = equipment,
                                      .kind = ContainerKind::Equipment,
                                      .title = "Equipment",
                                      .layout = ContainerLayout::equipment(),
                                      .character = character,
                                      .only_in_safe_area = false,
                                      .drop_command = "equipment.put",
                                      .record_owner = "character/" + character.value,
                                      .record_part = "equipment"},
                        player, std::nullopt);
    }
    const ItemBase* base = world.resource<const GridItemCatalog>().base(base_id);
    spawn_item(world,
               PlacedItem{.item = GridItem{.uid = ItemUid{.value = equip_slot_index(slot) + 1ULL},
                                           .base = std::string(base_id),
                                           .rarity = "common",
                                           .affixes = {},
                                           .level_requirement = 1,
                                           .quantity = 1,
                                           .size = base != nullptr ? base->size : UVec2{}},
                          .place = ItemPlace{.container = equipment, .x = equip_slot_index(slot), .y = 0, .rotated = false}},
               player);
}

}  // namespace retreat::combat_kit::testing
