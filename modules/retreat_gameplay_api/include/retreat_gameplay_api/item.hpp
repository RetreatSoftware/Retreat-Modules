// Items and inventories (port of `item.rs`): what a player carries, as data.
//
// Who writes what: the game inserts the ItemCatalog (what items exist; the same on server and clients); the inventory
// module owns Inventory (creates it, applies GrantRequested, uses items, empties it on death (ItemsLost) and on a new
// match); a weapon module only takes its own ammunition out, through AmmoSource; health acts on HealRequested.
// Nobody needs the inventory module: without an Inventory weapons are carried and their reserve is unlimited
// (owns_weapon, AmmoSource). Item ids are stable strings, so an inventory can be saved one day.
#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::gameplay_api {

// Names one kind of item (`health_kit`). One word, so commands can take it; never renamed.
struct ItemId {
    std::string value;
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const ItemId&) const = default;
};

// What an item does. Modules act on the kind, never on a particular id. Make one with ammo(), weapon_of() or heal().
struct ItemKind {
    enum class Kind : std::uint8_t {
        Ammo,    // reserve ammunition of `weapon`, one per round
        Weapon,  // carrying `weapon`; a weapon with no such item in the catalog is carried by everyone
        Heal     // used up to restore `hit_points`
    };
    Kind kind = Kind::Heal;
    WeaponKind weapon = WeaponKind::Rifle;
    std::uint32_t hit_points = 0;

    [[nodiscard]] static ItemKind ammo(WeaponKind weapon) {
        return ItemKind{.kind = Kind::Ammo, .weapon = weapon, .hit_points = 0};
    }
    [[nodiscard]] static ItemKind weapon_of(WeaponKind weapon) {
        return ItemKind{.kind = Kind::Weapon, .weapon = weapon, .hit_points = 0};
    }
    [[nodiscard]] static ItemKind heal(std::uint32_t hit_points) {
        return ItemKind{.kind = Kind::Heal, .weapon = WeaponKind::Rifle, .hit_points = hit_points};
    }
    [[nodiscard]] bool operator==(const ItemKind&) const = default;
};

// One item of the game.
struct ItemDefinition {
    ItemId id;
    // What a player reads.
    std::string name;
    ItemKind kind;
    // Most of it one player carries.
    std::uint32_t max_count = 0;
    [[nodiscard]] bool operator==(const ItemDefinition&) const = default;
};

// Every item of the game. Empty by default (no items); a game inserts its own before adding any module. A resource.
struct ItemCatalog {
    std::vector<ItemDefinition> items;

    // What is wrong, naming the item.
    [[nodiscard]] std::expected<void, GameplayError> validate() const;
    // nullptr when there is no such item.
    [[nodiscard]] const ItemDefinition* get(const ItemId& id) const;
    // The reserve ammunition of `weapon`, if the game has any.
    [[nodiscard]] const ItemDefinition* ammo_for(WeaponKind weapon) const;
    // The item that is carrying `weapon`, if the weapon has to be found.
    [[nodiscard]] const ItemDefinition* weapon_item(WeaponKind weapon) const;
};

// So many of one item.
struct ItemStack {
    ItemId item;
    std::uint32_t count = 0;
    static void net_fields(auto& self, auto&& field) {
        field("item", self.item);
        field("count", self.count);
    }
    [[nodiscard]] bool operator==(const ItemStack&) const = default;
};

// On a player: what it carries, one stack per item, in the order they were first received.
class Inventory {
public:
    Inventory() = default;
    explicit Inventory(std::uint32_t slots) : slots_(slots) {}

    [[nodiscard]] const std::vector<ItemStack>& stacks() const {
        return stacks_;
    }
    [[nodiscard]] std::uint32_t count(const ItemId& item) const;
    // How many more of `item` fit: up to its max_count, and none of a new item when every slot is taken.
    [[nodiscard]] std::uint32_t room_for(const ItemDefinition& item) const;
    // Adds up to `count`; returns how many were taken in.
    std::uint32_t add(const ItemDefinition& item, std::uint32_t count);
    // Removes up to `count`; returns how many there were to remove.
    std::uint32_t take(const ItemId& item, std::uint32_t count);
    // Empties it; returns what it held.
    std::vector<ItemStack> clear();

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.inventory"};
    static void net_fields(auto& self, auto&& field) {
        field("slots", self.slots_);
        field("stacks", self.stacks_);
    }
    [[nodiscard]] bool operator==(const Inventory&) const = default;

private:
    // Most different items at once.
    std::uint32_t slots_ = 0;
    // Never holds an empty stack.
    std::vector<ItemStack> stacks_;
};

// On a player: what it last picked up from the world, for whoever shows or sounds it. A new pickup is a higher count.
struct LastPickup {
    // How many ticks of this player's life in the session picked something up.
    std::uint32_t count = 0;
    // The kind of spot it came from; empty for what the dead dropped.
    std::optional<std::string> kind;
    // What was taken, in the order it was taken.
    std::vector<ItemStack> items;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.last_pickup"};
    static void net_fields(auto& self, auto&& field) {
        field("count", self.count);
        field("kind", self.kind);
        field("items", self.items);
    }
    [[nodiscard]] bool operator==(const LastPickup&) const = default;
};

// Whether a player with `inventory` (nullptr: none) carries `weapon`.
[[nodiscard]] bool owns_weapon(const Inventory* inventory, const ItemCatalog& catalog, WeaponKind weapon);
// Rounds of `weapon` a player with `inventory` has in reserve; empty is unlimited.
[[nodiscard]] std::optional<std::uint32_t> reserve_of(const Inventory* inventory, const ItemCatalog& catalog,
                                                      WeaponKind weapon);

// Where a weapon's reserve ammunition comes from: the player's inventory, or nowhere in particular (unlimited) without
// one or without such an item in the game. Holds pointers into the World: a local of one system.
struct AmmoSource {
    Inventory* inventory = nullptr;
    const ItemCatalog* catalog = nullptr;
    WeaponKind weapon = WeaponKind::Rifle;

    // Rounds in reserve; empty is unlimited.
    [[nodiscard]] std::optional<std::uint32_t> reserve() const {
        return reserve_of(inventory, *catalog, weapon);
    }
    // Takes up to `wanted` rounds; returns how many came.
    std::uint32_t take(std::uint32_t wanted);
};

// "Give this player an item" (message). Written in the pickup set or by a command.
struct GrantRequested {
    PlayerId player;
    ItemId item;
    std::uint32_t count = 0;
};

// A player died and lost everything it carried (message; read in the drops set). Not sent when a new match empties
// inventories.
struct ItemsLost {
    PlayerId player;
    std::vector<ItemStack> items;
    // The middle of the body when it died.
    Vec3 at;
};

// "Restore this many hit points" (message). Written for a used item; health acts on it.
struct HealRequested {
    PlayerId player;
    std::uint32_t amount = 0;
};

}  // namespace retreat::gameplay_api
