// World loot (port of `loot.rs`): loot tables, and loot piles that lie in the world for any player to open and take
// from (a monster's drop, a dungeon chest, a corpse).
//
// Tables (LootTables, game data): how many items of which bases and how much gold a table gives; roll_loot rolls one
// with the contract's item rolls.
//
// Piles. A pile is a bodyless entity `loot_<name>` with a LootPile (shared: title, item count, who has it open) and the
// engine's NetPose (where it is), plus LootPileContents on the authoritative machine only (the items themselves: not
// replicated, so nobody sees them before opening, and no size limit). The module that makes a pile owns its life; the
// `world_loot` module lets a player open the nearest pile within reach: the items appear in that player's container
// `loot/<character>` (ContainerKind::Loot), from which they are dragged into the bag like any move (atomic, saved), and
// the contents follow the container while it is open. One player has a pile open at a time. LootPileOpened tells the
// pile's owner. A pile with a LootPileRecord (a corpse) keeps its items in that record instead: the window saves there,
// so nothing is lost or doubled by a crash.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_roll.hpp"

namespace retreat::gameplay_api {

// A loot table (game data).
struct LootTable {
    // Stable id, one word.
    std::string id;
    // How many items (inclusive).
    std::pair<std::uint32_t, std::uint32_t> items{};
    // How much gold (inclusive; 0 for none).
    std::pair<std::uint32_t, std::uint32_t> gold{};
    // The bases items are rolled from (empty: every rollable base).
    std::vector<std::string> bases;
    [[nodiscard]] bool operator==(const LootTable&) const = default;
};

// Every loot table of a game, and the base gold is made of. A resource.
struct LootTables {
    std::vector<LootTable> tables;
    // The stackable base dropped as gold (`gold`).
    std::string gold_base;

    // nullptr when there is no such table.
    [[nodiscard]] const LootTable* table(std::string_view id) const;
    // Every problem of the tables against the item data (empty when valid).
    [[nodiscard]] std::vector<std::string> problems(const GridItemCatalog& catalog) const;
    [[nodiscard]] bool operator==(const LootTables&) const = default;
};

// Rolls `table` at `item_level`: its items (uids 0, for whoever stores them to give) and its gold as stacks of the gold
// base (each at most the base's stack size).
[[nodiscard]] std::vector<GridItem> roll_loot(const GridItemCatalog& catalog, const LootTables& tables,
                                              const LootTable& table, std::uint32_t item_level, Dice& dice);

// How a pile is drawn.
enum class LootLook : std::uint8_t {
    Chest,
    Drop,
    Corpse  // a dead character's body
};

// A loot pile in the world (shared). See the top of this file.
struct LootPile {
    // What players read (`Skeleton's loot`, `Chest`).
    std::string title;
    // How many items it holds.
    std::uint32_t items = 0;
    // The character that has it open.
    std::optional<CharacterId> opened_by;
    // How near a character's feet must be to open it (horizontal metres).
    float reach = 0.0F;
    // What it looks like.
    LootLook look = LootLook::Chest;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.loot_pile"};
    static void net_fields(auto& self, auto&& field) {
        field("title", self.title);
        field("items", self.items);
        field("opened_by", self.opened_by);
        field("reach", self.reach);
        field("look", self.look);
    }
    [[nodiscard]] bool operator==(const LootPile&) const = default;
};

// The items of a pile, on the authoritative machine only (see the top of this file). Items that were never stored have
// uid 0; they get one when they first enter a container.
struct LootPileContents {
    std::vector<GridItem> items;
    [[nodiscard]] bool operator==(const LootPileContents&) const = default;
};

// On a pile whose items are kept in a record (a corpse), on the authoritative machine only: the record (contract
// container format). A window on it saves to that record, so taking an item is one atomic write of the record and the
// looter's bag; the module that made the pile writes the record first and removes it with the pile.
struct LootPileRecord {
    engine_store::RecordKey key;
    [[nodiscard]] bool operator==(const LootPileRecord&) const = default;
};

// A player opened a pile (message, written by `world_loot` where the game is decided).
struct LootPileOpened {
    engine_api::Entity pile{};
    // The opener's body.
    engine_api::Entity body{};
};

// The entity name of the pile `name`: `loot_<name>`.
[[nodiscard]] std::string loot_pile_entity_name(std::string_view name);

// Spawns a pile `loot_<name>` at `position` (feet height) holding `items`. Authoritative machine.
engine_api::Entity spawn_loot_pile(engine_api::World& world, std::string_view name, std::string_view title,
                                   LootLook look, float reach, Vec3 position, std::vector<GridItem> items);

// Replaces a pile's items (and its shared count). Authoritative machine.
void set_loot_pile_contents(engine_api::World& world, engine_api::Entity pile, std::vector<GridItem> items);

}  // namespace retreat::gameplay_api
