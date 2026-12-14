// Grid items (port of `grid_item.rs`): item instances with a stable unique id, rolled from game data, that take
// `W x H` cells in containers. The stack Inventory of the arena (item.hpp) is a different, older model; a game uses one
// or the other.
//
// Data (GridItemCatalog, the game's resource): item bases, rarity tiers and affixes. The `item_rolls` module rolls
// instances from it; every other module reads it to know what a base is.
//
// Instances (GridItem): one entity per item, named item_entity_name() (`item_<uid>`), with GridItem and its ItemPlace
// (shared state, private to the owning player). The uid is unique on the server for ever (allocate_item_uids). The size
// is copied from the base when the item is made, so a saved placement stays valid when the base data changes.
#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

using UVec2 = coresdk_math::UVec2;

// Whether `id` is a data id: not empty, lowercase ASCII letters, digits and `_`.
[[nodiscard]] bool is_word(std::string_view id);

// The unique id of an item instance on a server; never reused.
struct ItemUid {
    std::uint64_t value = 0;
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const ItemUid&) const = default;
};

// The entity name of an item: `item_<uid>`.
[[nodiscard]] std::string item_entity_name(ItemUid uid);

// An equipment slot (no rings, amulet or back slot).
enum class EquipSlot : std::uint8_t { Head, Chest, Hands, Legs, Feet, MainHand, OffHand };

// Every slot, in the order of their index in an equipment container.
inline constexpr std::array<EquipSlot, 7> equip_slots = {EquipSlot::Head,   EquipSlot::Chest, EquipSlot::Hands,
                                                         EquipSlot::Legs,   EquipSlot::Feet,  EquipSlot::MainHand,
                                                         EquipSlot::OffHand};

// The slot's index in an equipment container (its place `x`).
[[nodiscard]] std::uint32_t equip_slot_index(EquipSlot slot);
[[nodiscard]] std::optional<EquipSlot> equip_slot_from_index(std::uint32_t index);
// The name players see.
[[nodiscard]] std::string_view label(EquipSlot slot);

// How a weapon is used.
enum class WeaponStyle : std::uint8_t {
    OneHanded,  // melee in the main hand; the off hand may hold a shield
    TwoHanded,  // melee in both hands
    Bow,        // shoots arrows
    Staff       // casts a bolt with mana
};

// Swung (the melee module) rather than shot (the ranged module).
[[nodiscard]] bool is_melee(WeaponStyle style);
[[nodiscard]] std::string_view label(WeaponStyle style);

// What a weapon does (game data, on its ItemBase). Numbers are the game's placeholders.
struct WeaponProfile {
    WeaponStyle style = WeaponStyle::OneHanded;
    // Hit points one hit takes before stats scale it.
    std::uint32_t damage = 0;
    // Time between two attacks.
    float attack_seconds = 0.0F;
    // Melee: how far a swing reaches. Bow and staff: how far a shot flies.
    float reach = 0.0F;
    // Stamina (melee, bow) or mana (staff) one attack costs.
    std::uint32_t cost = 0;
    [[nodiscard]] bool operator==(const WeaponProfile&) const = default;
};

// A kind of item (game data).
struct ItemBase {
    // Stable id, one word (`short_sword`); saved in records.
    std::string id;
    std::string name;
    // Cells it takes, upright.
    UVec2 size;
    // The slots it can be equipped in (none: not equipment).
    std::vector<EquipSlot> slots;
    // Takes the main hand and needs the off hand empty.
    bool two_handed = false;
    // Most items in one stack (1: never stacks).
    std::uint32_t max_stack = 0;
    // Whether random rolls may make it (false for gold and other fixed things).
    bool rollable = false;
    // The affixes it may roll (ids from GridItemCatalog::affixes).
    std::vector<std::string> affix_pool;
    // Icon (PNG in the game's assets), or none.
    std::optional<std::string> icon;
    // Background of its cells (sRGB).
    std::array<float, 3> color{};
    // A weapon: how it attacks (empty: not a weapon).
    std::optional<WeaponProfile> weapon;
    // A shield: held in the off hand, it blocks (the melee module).
    bool shield = false;
    [[nodiscard]] bool operator==(const ItemBase&) const = default;
};

// A rarity tier (game data).
struct ItemRarity {
    // Stable id (`common`); saved in records.
    std::string id;
    std::string name;
    // How often rolls pick it, relative to the others.
    std::uint32_t weight = 0;
    // How many affixes an item of this rarity rolls (inclusive).
    std::pair<std::uint32_t, std::uint32_t> affixes{};
    // Color of its name (sRGB).
    std::array<float, 3> color{};
    [[nodiscard]] bool operator==(const ItemRarity&) const = default;
};

// An affix (game data): a rolled number shown with a text.
struct ItemAffix {
    // Stable id (`strength`); saved in records.
    std::string id;
    // The text, with `{}` where the number goes (`+{} strength`).
    std::string text;
    // The rolled number at item level 1 (inclusive).
    std::int32_t min = 0;
    std::int32_t max = 0;
    // Added to both ends per item level above 1.
    std::int32_t per_level = 0;

    // The text of a rolled value.
    [[nodiscard]] std::string describe(std::int32_t value) const;
    [[nodiscard]] bool operator==(const ItemAffix&) const = default;
};

// All grid item data of a game (a resource; empty until the game inserts its own).
struct GridItemCatalog {
    std::vector<ItemBase> bases;
    // From most common to rarest.
    std::vector<ItemRarity> rarities;
    std::vector<ItemAffix> affixes;

    // nullptr when there is no such entry.
    [[nodiscard]] const ItemBase* base(std::string_view id) const;
    [[nodiscard]] const ItemRarity* rarity(std::string_view id) const;
    [[nodiscard]] const ItemAffix* affix(std::string_view id) const;
    // Every problem of the data, in plain language (empty when it is valid).
    [[nodiscard]] std::vector<std::string> problems() const;
    [[nodiscard]] bool operator==(const GridItemCatalog&) const = default;
};

// One rolled affix of an item.
struct RolledAffix {
    std::string affix;
    std::int32_t value = 0;
    static void net_fields(auto& self, auto&& field) {
        field("affix", self.affix);
        field("value", self.value);
    }
    [[nodiscard]] bool operator==(const RolledAffix&) const = default;
};

// An item instance (on its entity `item_<uid>`; shared, private to the owner).
struct GridItem {
    ItemUid uid;
    // ItemBase::id.
    std::string base;
    // ItemRarity::id.
    std::string rarity;
    std::vector<RolledAffix> affixes;
    // The character level needed to equip it.
    std::uint32_t level_requirement = 0;
    // How many are in this stack (1 for what does not stack).
    std::uint32_t quantity = 0;
    // Cells it takes upright (copied from the base when made).
    UVec2 size;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.grid_item"};
    static void net_fields(auto& self, auto&& field) {
        field("uid", self.uid);
        field("base", self.base);
        field("rarity", self.rarity);
        field("affixes", self.affixes);
        field("level_requirement", self.level_requirement);
        field("quantity", self.quantity);
        field("size_x", self.size.x);
        field("size_y", self.size.y);
    }
    [[nodiscard]] bool operator==(const GridItem&) const = default;
};

// A character's level (on its body; shared). Owned by the progression module; a body without it is level 1.
struct CharacterLevel {
    std::uint32_t value = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.character_level"};
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] bool operator==(const CharacterLevel&) const = default;
};

}  // namespace retreat::gameplay_api
