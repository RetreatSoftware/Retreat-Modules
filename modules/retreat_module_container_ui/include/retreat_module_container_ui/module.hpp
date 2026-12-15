// Container UI (crawler plan, phase 2): one grid UI for every item container of this machine's character (bag,
// equipment, town chest, an open loot pile, a vendor, the market and a trade). It draws through the engine's item grid
// windows: icons, drag and drop with `R` / right button to turn, scrolling, tooltips. It decides nothing about items: a
// drop runs the container's own drop command (`<drop_command> <uid> <x> <y> <0|1>`), which the owning module routes to
// the server.
//
// Opening. `I` (action `container_ui_toggle`; Escape, action `container_ui_close`, closes) or
// `container_ui.toggle|open|close` show the windows of the character's open containers (equipment left, bag, chest or
// loot right); opening releases the cursor. The windows open by themselves when a chest or a loot pile opens. The
// equipment's footer shows the level and, with progression, the stats (`CharacterStats`, gear included). They show only
// what this machine sees (containers are private to their player).
//
// What a window shows (pure `container_view`): items with their base's icon and color (a hint of the rarity color),
// stack counts; tooltips with the name in the rarity's color, rarity and kind, rolled affixes, stack size, "Two-handed"
// and the level requirement (red while the character's level is below it); the bag's footer the carried gold and the
// safe balance; the equipment's footer the level. Equipment slots are laid out by `equipment_slots`.
//
// Notices (the contract's `ItemNotice`, e.g. "needs level 5"; `assert.item_notice <text...>`): shown at the bottom of
// the view for `ContainerUiConfig::notice_seconds`.
//
// Render-only: nothing here changes the simulation.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/grid_item.hpp"

namespace retreat::modules_container_ui {

// Numbers of the container UI (placeholders; insert before installing the module to change).
struct ContainerUiConfig {
    // How long an item notice stays on screen.
    float notice_seconds = 4.0F;
    // The base whose stacks the bag's footer counts as carried gold.
    std::string gold_base = "gold";
};

// Whether this machine shows its containers (UI state of this machine, not simulation).
struct ContainerWindows {
    bool open = false;
    // Mouse look was on when the windows opened, so closing them turns it back on.
    bool restore_cursor = false;
};

// The HUD widget of the notice line.
inline constexpr const char* notice_widget_id = "item_notice";

// The window id of a container kind.
[[nodiscard]] std::string_view window_id(gameplay_api::ContainerKind kind);

// Where each equipment slot is drawn (in cells of a 6 x 7 canvas), in `equip_slots` order.
[[nodiscard]] std::vector<engine_api::UiGridSlot> equipment_slots();

// The tooltip of an item for a character of `level`; a shop's copy shows its price.
[[nodiscard]] std::vector<engine_api::UiTooltipLine> item_tooltip(const gameplay_api::GridItemCatalog& catalog,
                                                                  const gameplay_api::PlacedItem& placed,
                                                                  std::uint32_t level,
                                                                  const gameplay_api::ShopPrice* price);

// What a window shows besides its container and items: the character's level, the safe balance (none: no wallet), the
// owning module's footer and the shop prices of the items (by uid).
struct ViewFacts {
    std::uint32_t level = 0;
    std::optional<std::uint64_t> balance;
    std::optional<std::string> footer;
    std::vector<std::pair<gameplay_api::ItemUid, gameplay_api::ShopPrice>> prices;
};

// The window of `container` holding `items`. Pure.
[[nodiscard]] engine_api::UiGridView container_view(const gameplay_api::GridItemCatalog& catalog,
                                                    const ContainerUiConfig& config,
                                                    const gameplay_api::ItemContainer& container,
                                                    std::span<const gameplay_api::PlacedItem> items,
                                                    const ViewFacts& facts);

// Whether a container of `kind` opens the windows by itself when it appears (a chest, a loot pile, a shop, a trade).
// Pure.
[[nodiscard]] bool opens_windows(gameplay_api::ContainerKind kind);

// Whether the window of a container of `kind` holding `items` is shown while the windows are open: every container,
// except the trade offer (it always exists while playing), which shows during a trade (`trading`: the partner's offer
// is open) or while it still holds items. Pure.
[[nodiscard]] bool window_wanted(gameplay_api::ContainerKind kind, std::size_t items, bool trading);

// Adds the container windows, the `container_ui.*` commands and the `I` key.
void install_container_ui(engine_api::App& app);

}  // namespace retreat::modules_container_ui
