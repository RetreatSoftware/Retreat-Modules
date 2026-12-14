// Item containers (port of `container.rs`): a character's bag, equipment, town chest, loot window, shop, trade offer. A
// container is an entity with ItemContainer; every item in it is an entity with GridItem and an ItemPlace naming the
// container. Both are shared state, private to the owning player (NetPrivateTo).
//
// Who owns what. The module that makes a container owns it: it spawns it (and its items) when the character enters,
// loads and keeps its record, removes it when the character leaves, and registers its drop command
// (ItemContainer::drop_command, run by the container UI as `<drop_command> <uid> <x> <y> <0|1>`). A move between
// containers of different modules goes through the one contract operation move_item (item_world.hpp), which checks both
// sides' rules from the data here and writes both containers' records in one atomic batch.
//
// Pure rules here: fits_in_grid, first_free_spot, check_equip, plan_move, arrange_items, plan_stack_add.
#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/grid_item.hpp"

namespace retreat::gameplay_api {

// `text` with ASCII letters in lowercase (window titles in player messages).
[[nodiscard]] std::string lowercase_ascii(std::string_view text);

// A container, unique on the server: `<kind>/<character>` (`bag/alice-1`).
struct ContainerId {
    std::string value;
    static void net_fields(auto& self, auto&& field) {
        field("value", self.value);
    }
    [[nodiscard]] auto operator<=>(const ContainerId&) const = default;
};

// What a container is (decides how the UI shows it and which rules apply).
enum class ContainerKind : std::uint8_t {
    Bag,
    Equipment,
    Chest,
    // What a player sees of an open loot pile (loot.hpp).
    Loot,
    // An NPC vendor's stock as this character sees it: display copies with a ShopPrice, never saved.
    Vendor,
    // The player market's listings as this character sees them: display copies with a ShopPrice, never saved.
    Market,
    // What this character offers in a direct trade: real items, saved, and carried (a death drops them like the bag),
    // so an offer is never a safe pocket.
    TradeOffer,
    // What the trade partner offers, as this character sees it: display copies, never saved.
    TradeView
};

// Every kind, in a fixed order.
inline constexpr std::array<ContainerKind, 8> container_kinds = {
    ContainerKind::Bag,    ContainerKind::Equipment, ContainerKind::Chest,      ContainerKind::Loot,
    ContainerKind::Vendor, ContainerKind::Market,    ContainerKind::TradeOffer, ContainerKind::TradeView};

// Whether a character carries what is in it: what a death leaves in the corpse (bag, equipment, trade offer).
[[nodiscard]] bool is_carried(ContainerKind kind);
// Whether its items are real and saved in its record. A container that is not saved holds display copies (a shop's
// stock, a listing, the trade partner's offer): they are never written to any record (apply_item_transaction refuses
// them) and never moved by move_item (a shop's copy dragged into the bag becomes a ShopTakeRequested instead).
[[nodiscard]] bool is_saved(ContainerKind kind);
// Whether it is a shop (its copies are bought by dragging them into the bag).
[[nodiscard]] bool is_shop(ContainerKind kind);
// The word used in ids and entity names.
[[nodiscard]] std::string_view word(ContainerKind kind);

// The id of a character's container of `kind`.
[[nodiscard]] ContainerId container_id(ContainerKind kind, const CharacterId& character);
// The entity name of a container: `container_<kind>_<character>`.
[[nodiscard]] std::string container_entity_name(const ContainerId& id);

// How a container holds items. Make one with grid() or equipment().
struct ContainerLayout {
    enum class Kind : std::uint8_t {
        Grid,      // items take `size` cells from their top-left cell
        Equipment  // one item per EquipSlot; an item's place `x` is the slot index
    };
    Kind kind = Kind::Equipment;
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    // How many rows a window shows at once (0: all; fewer scroll).
    std::uint32_t visible_rows = 0;

    [[nodiscard]] static ContainerLayout grid(std::uint32_t columns, std::uint32_t rows, std::uint32_t visible_rows) {
        return ContainerLayout{.kind = Kind::Grid, .columns = columns, .rows = rows, .visible_rows = visible_rows};
    }
    [[nodiscard]] static ContainerLayout equipment() {
        return ContainerLayout{};
    }
    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
        field("columns", self.columns);
        field("rows", self.rows);
        field("visible_rows", self.visible_rows);
    }
    [[nodiscard]] bool operator==(const ContainerLayout&) const = default;
};

// A container (on its entity; shared, private to the owning player).
struct ItemContainer {
    ContainerId id;
    ContainerKind kind = ContainerKind::Bag;
    // Window title.
    std::string title;
    ContainerLayout layout;
    // The character whose container it is: only that character's player may move its items.
    CharacterId character;
    // Items may go in or out only while the character stands in a safe area (the town chest).
    bool only_in_safe_area = false;
    // The command a drop on it runs: `<drop_command> <uid> <x> <y> <0|1>`.
    std::string drop_command;
    // Where its items are saved: record owner and part (the owning module's id).
    std::string record_owner;
    std::string record_part;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.item_container"};
    static void net_fields(auto& self, auto&& field) {
        field("id", self.id);
        field("kind", self.kind);
        field("title", self.title);
        field("layout", self.layout);
        field("character", self.character);
        field("only_in_safe_area", self.only_in_safe_area);
        field("drop_command", self.drop_command);
        field("record_owner", self.record_owner);
        field("record_part", self.record_part);
    }
    [[nodiscard]] bool operator==(const ItemContainer&) const = default;
};

// The line a container's window shows below its cells, set by the module that owns the container (on the container
// entity; shared, private). Without it the container UI writes its own.
struct ContainerFooter {
    std::string text;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.container_footer"};
    static void net_fields(auto& self, auto&& field) {
        field("text", self.text);
    }
    [[nodiscard]] bool operator==(const ContainerFooter&) const = default;
};

// Where an item is (on the item entity; shared, private).
struct ItemPlace {
    ContainerId container;
    // Top-left cell of a grid, or the slot index of equipment.
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    // Turned 90 degrees in a grid (covers `size.y` x `size.x` cells).
    bool rotated = false;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.item_place"};
    static void net_fields(auto& self, auto&& field) {
        field("container", self.container);
        field("x", self.x);
        field("y", self.y);
        field("rotated", self.rotated);
    }
    [[nodiscard]] bool operator==(const ItemPlace&) const = default;
};

// The cells an item covers as placed.
[[nodiscard]] UVec2 placed_size(UVec2 size, bool rotated);

// An item and where it is, as rules see it.
struct PlacedItem {
    GridItem item;
    ItemPlace place;
    [[nodiscard]] bool operator==(const PlacedItem&) const = default;
};

// The items of `items` (except `ignore`) that the cells `at`..`at + size` touch. Points into `items`.
[[nodiscard]] std::vector<const PlacedItem*> items_under(std::span<const PlacedItem> items, ItemUid ignore, UVec2 at,
                                                         UVec2 size);
// Whether cells `at`..`at + size` lie inside a `columns` x `rows` grid and touch no item of `items` other than
// `ignore`.
[[nodiscard]] bool fits_in_grid(std::uint32_t columns, std::uint32_t rows, std::span<const PlacedItem> items,
                                ItemUid ignore, UVec2 at, UVec2 size);

// A free place in a grid.
struct GridSpot {
    UVec2 at;
    bool rotated = false;
    [[nodiscard]] bool operator==(const GridSpot&) const = default;
};

// The first free place for an item of `size` in a grid: row by row, left to right, upright first and then turned.
// Empty when it fits nowhere.
[[nodiscard]] std::optional<GridSpot> first_free_spot(std::uint32_t columns, std::uint32_t rows,
                                                      std::span<const PlacedItem> items, UVec2 size);

// Whether `item` may go in `slot` of an equipment container holding `equipped` (by a character of `level`); the error
// is for the player. Rules: the base lists the slot, the level is reached, the slot is empty, a two-handed item needs
// the off hand empty, nothing goes in the off hand while the main hand holds a two-handed item.
[[nodiscard]] std::expected<void, GameplayError> check_equip(const GridItemCatalog& catalog, const GridItem& item,
                                                             EquipSlot slot, std::span<const PlacedItem> equipped,
                                                             std::uint32_t level);

// What a move does. Make one with placed() or stacked().
struct MoveOutcome {
    enum class Kind : std::uint8_t {
        Placed,  // the item goes to `place`
        Stacked  // `amount` of the item joins the stack `into`; the rest (if any) stays where it was
    };
    Kind kind = Kind::Placed;
    ItemPlace place;
    ItemUid into;
    std::uint32_t amount = 0;

    [[nodiscard]] static MoveOutcome placed(ItemPlace place) {
        return MoveOutcome{.kind = Kind::Placed, .place = std::move(place), .into = {}, .amount = 0};
    }
    [[nodiscard]] static MoveOutcome stacked(ItemUid into, std::uint32_t amount) {
        return MoveOutcome{.kind = Kind::Stacked, .place = {}, .into = into, .amount = amount};
    }
    [[nodiscard]] bool operator==(const MoveOutcome&) const = default;
};

// The facts a move is judged on. A local of one call.
struct MoveContext {
    // Points into the caller's catalog (the World resource).
    const GridItemCatalog* catalog = nullptr;
    // The level of the moving character (1 without progression).
    std::uint32_t level = 1;
    // Whether the character stands in a safe area.
    bool in_safe_area = false;
};

// Decides moving `item` (now in `from`) to `(x, y, rotated)` of `to`, which holds `to_items`. Pure; the error is for
// the player. Ownership is checked by the caller.
[[nodiscard]] std::expected<MoveOutcome, GameplayError> plan_move(const MoveContext& context, const GridItem& item,
                                                                  const ItemContainer& from, const ItemContainer& to,
                                                                  std::span<const PlacedItem> to_items, std::uint32_t x,
                                                                  std::uint32_t y, bool rotated);

// One item of an arranged grid: its top-left cell and whether it is turned.
struct ArrangedItem {
    GridItem item;
    UVec2 at;
    bool rotated = false;
};

struct ArrangedItems {
    std::uint32_t rows = 0;
    std::vector<ArrangedItem> items;
};

// Places `items` (in order, each at its first free spot) in a grid of `columns`, with as many rows as they need: at
// least `min_rows`, at most `max_rows` (what does not fit then is left out). Pure. Used for windows that show a list of
// items (a loot pile, a shop).
[[nodiscard]] ArrangedItems arrange_items(std::span<const GridItem> items, std::uint32_t columns,
                                          std::uint32_t min_rows, std::uint32_t max_rows);

// A new stack plan_stack_add wants: its top-left cell, whether it is turned, how many.
struct NewStack {
    UVec2 at;
    bool rotated = false;
    std::uint32_t quantity = 0;
    [[nodiscard]] bool operator==(const NewStack&) const = default;
};

struct StackPlan {
    // Existing stacks with their new quantity.
    std::vector<PlacedItem> grown;
    std::vector<NewStack> new_stacks;
};

// Where `quantity` of the stackable `base` (upright `size`, at most `max_stack` per stack) goes in a `columns` x `rows`
// grid holding `items`: first onto stacks of the same base (by uid), then into new stacks at free spots. Empty when not
// all of it fits. Pure.
[[nodiscard]] std::optional<StackPlan> plan_stack_add(std::uint32_t columns, std::uint32_t rows,
                                                      std::span<const PlacedItem> items, std::string_view base,
                                                      UVec2 size, std::uint32_t max_stack, std::uint32_t quantity);

}  // namespace retreat::gameplay_api
