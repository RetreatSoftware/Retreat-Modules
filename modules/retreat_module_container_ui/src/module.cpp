#include "retreat_module_container_ui/module.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/input_key.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/ui_color.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/stats.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::modules_container_ui {

namespace {

using engine_api::CommandArgs;
using engine_api::CommandOutcome;
using engine_api::CommandResult;
using engine_api::Entity;
using engine_api::SrgbColor;
using engine_api::World;
using gameplay_api::ContainerKind;
using gameplay_api::ItemContainer;
using gameplay_api::PlacedItem;

constexpr SrgbColor requirement_met{0.6F, 0.6F, 0.65F};
constexpr SrgbColor requirement_missed{0.95F, 0.3F, 0.3F};
constexpr SrgbColor affix_color{0.55F, 0.75F, 1.0F};
constexpr SrgbColor detail_color{0.85F, 0.85F, 0.85F};
constexpr SrgbColor price_color{1.0F, 0.85F, 0.35F};

// What this machine remembers between frames (C++ has no `Local`; UI state of this machine, never simulated).
struct ContainerUiMemory {
    // A chest-like container was open in the last frame (so a new one opens the windows once).
    bool chest_was_open = false;
    // The serial of the notice shown last and the real time it first showed.
    std::optional<std::pair<std::uint32_t, float>> last_notice;
};

[[nodiscard]] bool is_live(World& world, Entity entity) {
    return !world.has<engine_api::RetiredEntity>(entity) && !world.has<engine_api::RemoveNetEntity>(entity);
}

SrgbColor srgb(const std::array<float, 3>& color) {
    return SrgbColor{color[0], color[1], color[2]};
}

void set_open(World& world, bool open) {
    auto& windows = world.resource<ContainerWindows>();
    if (windows.open == open) {
        return;
    }
    windows.open = open;
    if (!open) {
        return;
    }
    // The pointer is needed to drag items; remember whether mouse look was on.
    bool was_captured = false;
    if (auto* cursor = world.try_resource<engine_api::CursorCapture>()) {
        was_captured = std::exchange(cursor->wanted, false);
    }
    windows.restore_cursor = was_captured;
}

// After the windows close, gives mouse look back if it was on when they opened. Runs in a system, not in the close
// command: Escape also runs `input.release_cursor` in the same tick, and the order of the two commands must not decide
// the result.
void restore_cursor_after_close(World& world) {
    auto& windows = world.resource<ContainerWindows>();
    if (windows.open || !windows.restore_cursor) {
        return;
    }
    windows.restore_cursor = false;
    if (auto* cursor = world.try_resource<engine_api::CursorCapture>()) {
        cursor->wanted = true;
    }
}

CommandResult toggle_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    set_open(world, !world.resource<ContainerWindows>().open);
    return CommandOutcome::proceed();
}

CommandResult open_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    set_open(world, true);
    return CommandOutcome::proceed();
}

CommandResult close_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    set_open(world, false);
    return CommandOutcome::proceed();
}

// The footer the owning module set on `container`'s entity, if any.
std::optional<std::string> container_footer(World& world, const ItemContainer& container) {
    const auto entity = gameplay_api::container_entity(world, container.id);
    if (!entity) {
        return std::nullopt;
    }
    const auto* footer = world.try_get<const gameplay_api::ContainerFooter>(*entity);
    return footer != nullptr ? std::optional<std::string>(footer->text) : std::nullopt;
}

// The shop prices of `items` (display copies in a shop carry one).
std::vector<std::pair<gameplay_api::ItemUid, gameplay_api::ShopPrice>> item_prices(World& world,
                                                                                   std::span<const PlacedItem> items) {
    std::vector<std::pair<gameplay_api::ItemUid, gameplay_api::ShopPrice>> prices;
    for (const PlacedItem& placed : items) {
        const auto entity = gameplay_api::named_entity(world, gameplay_api::item_entity_name(placed.item.uid));
        if (!entity) {
            continue;
        }
        if (const auto* price = world.try_get<const gameplay_api::ShopPrice>(*entity)) {
            prices.emplace_back(placed.item.uid, *price);
        }
    }
    return prices;
}

// Writes this machine's containers into the engine's grid windows (only what changed).
void show_containers(World& world) {
    auto& memory = world.resource<ContainerUiMemory>();
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    const auto playing = player ? gameplay_api::playing_body(world, *player) : std::nullopt;
    std::vector<std::pair<std::string_view, engine_api::UiGridView>> wanted;
    if (playing) {
        std::vector<ItemContainer> containers;
        for (const Entity entity : world.holders_of<ItemContainer>()) {
            if (is_live(world, entity) && world.get<const ItemContainer>(entity).character == playing->character.id) {
                containers.push_back(world.get<const ItemContainer>(entity));
            }
        }
        const bool chest_open =
            std::ranges::any_of(containers, [](const ItemContainer& c) { return opens_windows(c.kind); });
        if (chest_open && !memory.chest_was_open) {
            set_open(world, true);
        }
        memory.chest_was_open = chest_open;
        if (world.resource<ContainerWindows>().open) {
            const std::uint32_t level = gameplay_api::character_level(world, playing->entity);
            std::optional<std::uint64_t> balance;
            for (const Entity entity : world.holders_of<gameplay_api::Wallet>()) {
                if (is_live(world, entity) &&
                    world.get<const gameplay_api::Wallet>(entity).character == playing->character.id) {
                    balance = world.get<const gameplay_api::Wallet>(entity).balance;
                    break;
                }
            }
            const gameplay_api::GridItemCatalog catalog = world.resource<gameplay_api::GridItemCatalog>();
            const ContainerUiConfig config = world.resource<ContainerUiConfig>();
            const bool trading = std::ranges::any_of(
                containers, [](const ItemContainer& c) { return c.kind == ContainerKind::TradeView; });
            for (const ItemContainer& container : containers) {
                const std::vector<PlacedItem> items = gameplay_api::container_items(world, container.id);
                if (!window_wanted(container.kind, items.size(), trading)) {
                    continue;
                }
                const ViewFacts facts{.level = level,
                                      .balance = balance,
                                      .footer = container_footer(world, container),
                                      .prices = item_prices(world, items)};
                engine_api::UiGridView view = container_view(catalog, config, container, items, facts);
                // Gear gives stats (crawler phase 3): the equipment shows what they come to.
                if (container.kind == ContainerKind::Equipment) {
                    if (const auto* stats = world.try_get<const gameplay_api::CharacterStats>(playing->entity)) {
                        view.footer = std::format("Level {}   {}", level, stats->stats.describe());
                    }
                }
                wanted.emplace_back(window_id(container.kind), std::move(view));
            }
        }
    } else {
        memory.chest_was_open = false;
    }
    std::vector<std::string> shown;
    for (const auto& window : world.resource<engine_api::UiGrids>().views()) {
        shown.emplace_back(window.id);
    }
    for (const ContainerKind kind : gameplay_api::container_kinds) {
        const std::string_view id = window_id(kind);
        const auto found = std::ranges::find_if(wanted, [id](const auto& entry) { return entry.first == id; });
        if (found != wanted.end()) {
            auto& grids = world.resource<engine_api::UiGrids>();
            const engine_api::UiGridView* current = grids.view(id);
            if (current == nullptr || !(*current == found->second)) {
                grids.set_view(id, found->second);
            }
        } else if (std::ranges::find(shown, id) != shown.end()) {
            world.resource<engine_api::UiGrids>().remove_view(id);
        }
    }
}

// Shows a new item notice for a few seconds.
void show_notice(World& world) {
    auto& memory = world.resource<ContainerUiMemory>();
    const float now = static_cast<float>(world.resource<engine_api::RealTime>().elapsed_ns()) / 1.0e9F;
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    std::optional<gameplay_api::ItemNotice> notice;
    if (player) {
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            if (const auto* found = world.try_get<const gameplay_api::ItemNotice>(playing->entity)) {
                notice = *found;
            }
        }
    }
    const float seconds = world.resource<ContainerUiConfig>().notice_seconds;
    std::string text;
    if (notice) {
        if (!memory.last_notice || memory.last_notice->first != notice->serial) {
            memory.last_notice = std::pair{notice->serial, now};
        }
        if (now - memory.last_notice->second < seconds) {
            text = notice->text;
        }
    }
    auto& hud = world.resource<engine_api::UiHud>();
    const engine_api::HudState* widget = hud.widget(notice_widget_id);
    if (widget != nullptr && widget->text == text) {
        return;
    }
    const auto set_text = hud.set_text(notice_widget_id, std::move(text));
    if (!set_text) {
        throw engine_api::FatalError(set_text.error());
    }
    const auto set_style = hud.set_style(
        notice_widget_id,
        engine_api::HudStyle{.color = SrgbColor{1.0F, 0.85F, 0.4F}, .panel = SrgbColor{0.0F, 0.0F, 0.0F, 0.6F}});
    if (!set_style) {
        throw engine_api::FatalError(set_style.error());
    }
}

// `assert.item_notice <text...>`: the last item notice of this machine's character is this text (a refused move, a full
// bag; refusals are notices, not errors).
CommandResult assert_notice_command(World& world, const CommandArgs& args) {
    std::string expected;
    for (const std::string& word : args.rest(0)) {
        expected += expected.empty() ? word : " " + word;
    }
    if (expected.empty()) {
        return std::unexpected(args.failure("expected the notice text"));
    }
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::unexpected(args.failure("this machine has no player"));
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected(args.failure("this machine's player is not playing a character"));
    }
    const auto* notice = world.try_get<const gameplay_api::ItemNotice>(playing->entity);
    const std::string actual = notice != nullptr ? notice->text : std::string{};
    if (actual == expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("the item notice is `{}`, expected `{}`", actual, expected)));
}

// `assert.items_visible <count>`: how many items this machine knows of (a client knows only its own player's items:
// they are private).
CommandResult assert_visible_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::size_t actual = 0;
    for (const Entity entity : world.holders_of<gameplay_api::GridItem>()) {
        if (is_live(world, entity)) {
            actual += 1;
        }
    }
    if (actual == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("this machine knows {} items, expected {}", actual, *expected)));
}

// The cells of one equipment slot's rectangle.
struct SlotRect {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t w = 0;
    std::uint32_t h = 0;
};

SlotRect slot_rect(gameplay_api::EquipSlot slot) {
    switch (slot) {
        case gameplay_api::EquipSlot::Head:
            return {.x = 2, .y = 0, .w = 2, .h = 2};
        case gameplay_api::EquipSlot::Chest:
            return {.x = 2, .y = 2, .w = 2, .h = 3};
        case gameplay_api::EquipSlot::Hands:
            return {.x = 0, .y = 4, .w = 2, .h = 2};
        case gameplay_api::EquipSlot::Legs:
            return {.x = 2, .y = 5, .w = 2, .h = 2};
        case gameplay_api::EquipSlot::Feet:
            return {.x = 4, .y = 4, .w = 2, .h = 2};
        case gameplay_api::EquipSlot::MainHand:
            return {.x = 0, .y = 1, .w = 2, .h = 3};
        case gameplay_api::EquipSlot::OffHand:
            return {.x = 4, .y = 1, .w = 2, .h = 3};
    }
    return {};
}

}  // namespace

std::string_view window_id(ContainerKind kind) {
    return gameplay_api::word(kind);
}

std::vector<engine_api::UiGridSlot> equipment_slots() {
    std::vector<engine_api::UiGridSlot> slots;
    for (const gameplay_api::EquipSlot slot : gameplay_api::equip_slots) {
        const SlotRect rect = slot_rect(slot);
        slots.push_back(engine_api::UiGridSlot{.label = std::string(gameplay_api::label(slot)),
                                               .x = rect.x,
                                               .y = rect.y,
                                               .size = engine_api::UiCell{rect.w, rect.h}});
    }
    return slots;
}

std::vector<engine_api::UiTooltipLine> item_tooltip(const gameplay_api::GridItemCatalog& catalog,
                                                    const PlacedItem& placed, std::uint32_t level,
                                                    const gameplay_api::ShopPrice* price) {
    const gameplay_api::GridItem& item = placed.item;
    const gameplay_api::ItemBase* base = catalog.base(item.base);
    const gameplay_api::ItemRarity* rarity = catalog.rarity(item.rarity);
    const std::string name = base != nullptr ? base->name : item.base;
    const SrgbColor name_color = rarity != nullptr ? srgb(rarity->color) : SrgbColor::white();
    std::vector<engine_api::UiTooltipLine> lines{{.text = name, .color = name_color}};
    std::string kind = "Item";
    if (base != nullptr && !base->slots.empty()) {
        kind.clear();
        for (const gameplay_api::EquipSlot slot : base->slots) {
            kind +=
                kind.empty() ? std::string(gameplay_api::label(slot)) : " / " + std::string(gameplay_api::label(slot));
        }
    }
    const std::string rarity_name = rarity != nullptr ? rarity->name : item.rarity;
    const bool stacks = base != nullptr && base->max_stack > 1;
    if (!stacks) {
        lines.push_back({.text = std::format("{} - {}", rarity_name, kind), .color = detail_color});
    }
    for (const gameplay_api::RolledAffix& rolled : item.affixes) {
        const gameplay_api::ItemAffix* affix = catalog.affix(rolled.affix);
        lines.push_back({.text = affix != nullptr ? affix->describe(rolled.value)
                                                  : std::format("{} {}", rolled.value, rolled.affix),
                         .color = affix_color});
    }
    if (base != nullptr) {
        if (stacks) {
            lines.push_back({.text = std::format("{} of {}", item.quantity, base->max_stack), .color = detail_color});
        }
        if (base->two_handed) {
            lines.push_back({.text = "Two-handed", .color = detail_color});
        }
    }
    if (price != nullptr) {
        lines.push_back({.text = std::format("Price: {} gold", price->gold), .color = price_color});
        if (!price->note.empty()) {
            lines.push_back({.text = price->note, .color = detail_color});
        }
    }
    if (item.level_requirement > 1) {
        lines.push_back({.text = std::format("Requires level {}", item.level_requirement),
                         .color = level >= item.level_requirement ? requirement_met : requirement_missed});
    }
    return lines;
}

engine_api::UiGridView container_view(const gameplay_api::GridItemCatalog& catalog, const ContainerUiConfig& config,
                                      const ItemContainer& container, std::span<const PlacedItem> items,
                                      const ViewFacts& facts) {
    std::uint32_t columns = 6;
    std::uint32_t rows = 7;
    std::uint32_t visible_rows = 0;
    std::optional<std::vector<engine_api::UiGridSlot>> slots;
    if (container.layout.kind == gameplay_api::ContainerLayout::Kind::Grid) {
        columns = container.layout.columns;
        rows = container.layout.rows;
        visible_rows = container.layout.visible_rows;
    } else {
        slots = equipment_slots();
    }
    std::vector<engine_api::UiGridItem> grid_items;
    for (const PlacedItem& placed : items) {
        const gameplay_api::ItemBase* base = catalog.base(placed.item.base);
        const std::array<float, 3> base_color = base != nullptr ? base->color : std::array<float, 3>{0.4F, 0.4F, 0.4F};
        const gameplay_api::ItemRarity* rarity = catalog.rarity(placed.item.rarity);
        const std::array<float, 3> rarity_color = rarity != nullptr ? rarity->color : base_color;
        const auto tint = [&](std::size_t i) { return (base_color[i] * 0.75F) + (rarity_color[i] * 0.25F); };
        std::string label;
        if (placed.item.quantity > 1) {
            label = std::to_string(placed.item.quantity);
        } else if (base == nullptr || !base->icon.has_value()) {
            label = base != nullptr ? base->name : placed.item.base;
        }
        const gameplay_api::ShopPrice* price = nullptr;
        for (const auto& [uid, shop_price] : facts.prices) {
            if (uid == placed.item.uid) {
                price = &shop_price;
                break;
            }
        }
        grid_items.push_back(engine_api::UiGridItem{.id = std::to_string(placed.item.uid.value),
                                                    .x = placed.place.x,
                                                    .y = placed.place.y,
                                                    .size = engine_api::UiCell{placed.item.size.x, placed.item.size.y},
                                                    .rotated = placed.place.rotated,
                                                    .color = SrgbColor{tint(0), tint(1), tint(2)},
                                                    .image = base != nullptr ? base->icon : std::nullopt,
                                                    .label = std::move(label),
                                                    .tooltip = item_tooltip(catalog, placed, facts.level, price)});
    }
    std::string footer;
    std::int32_t order = 0;
    switch (container.kind) {
        case ContainerKind::Bag: {
            std::uint64_t carried = 0;
            for (const PlacedItem& placed : items) {
                if (placed.item.base == config.gold_base) {
                    carried += placed.item.quantity;
                }
            }
            footer = facts.balance ? std::format("Gold carried: {}   Safe balance: {}", carried, *facts.balance)
                                   : std::format("Gold carried: {}", carried);
            order = 1;
            break;
        }
        case ContainerKind::Equipment:
            footer = std::format("Level {}", facts.level);
            order = 0;
            break;
        case ContainerKind::Chest:
            footer = "Safe: never lost";
            order = 2;
            break;
        case ContainerKind::Loot:
            footer = "Drag what you want into the bag";
            order = 3;
            break;
        case ContainerKind::Vendor:
            footer = "Drag into the bag to buy; drop here to sell";
            order = 2;
            break;
        case ContainerKind::Market:
            footer = "Drag into the bag to buy";
            order = 2;
            break;
        case ContainerKind::TradeOffer:
            footer = "Drag here what you offer";
            order = 2;
            break;
        case ContainerKind::TradeView:
            footer = "What you get";
            order = 3;
            break;
    }
    if (facts.footer) {
        footer = *facts.footer;
    }
    return engine_api::UiGridView{.title = container.title,
                                  .columns = columns,
                                  .rows = rows,
                                  .visible_rows = visible_rows,
                                  .slots = std::move(slots),
                                  .items = std::move(grid_items),
                                  .drop_command = container.drop_command,
                                  .order = order,
                                  .footer = std::move(footer)};
}

bool opens_windows(ContainerKind kind) {
    return kind == ContainerKind::Chest || kind == ContainerKind::Loot || kind == ContainerKind::Vendor ||
           kind == ContainerKind::Market || kind == ContainerKind::TradeView;
}

bool window_wanted(ContainerKind kind, std::size_t items, bool trading) {
    return kind != ContainerKind::TradeOffer || trading || items > 0;
}

void install_container_ui(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::add_ui_grid_contract(app);
    app.world().init_resource<ContainerUiConfig>();
    app.world().init_resource<ContainerWindows>();
    app.world().init_resource<ContainerUiMemory>();
    engine_api::register_command(app, "container_ui.toggle", "container_ui.toggle", &toggle_command);
    engine_api::register_command(app, "container_ui.open", "container_ui.open", &open_command);
    engine_api::register_command(app, "container_ui.close", "container_ui.close", &close_command);
    engine_api::register_command(app, "assert.items_visible", "assert.items_visible <count>", &assert_visible_command);
    engine_api::register_command(app, "assert.item_notice", "assert.item_notice <text...>", &assert_notice_command);
    engine_api::register_action(app, {.id = "container_ui_toggle",
                                      .command_line = "container_ui.toggle",
                                      .default_keys = {engine_api::InputKey::I}});
    // Escape only closes (never opens), so it does nothing while the windows are shut.
    engine_api::register_action(app, {.id = "container_ui_close",
                                      .command_line = "container_ui.close",
                                      .default_keys = {engine_api::InputKey::Escape}});
    engine_api::register_hud_widget(app, {.id = notice_widget_id,
                                          .anchor = engine_api::HudAnchor::BottomCenter,
                                          .kind = engine_api::HudKind::text(22.0F),
                                          .visible = true});
    const std::vector<std::string> write_views{std::string(engine_api::write_grid_views_set)};
    app.add_system(
        engine_api::Schedule::Update,
        engine_api::system_desc("container_ui.restore_cursor", &restore_cursor_after_close, {}, {}, write_views));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("container_ui.show_containers", &show_containers,
                                           {"container_ui.restore_cursor"}, {}, write_views));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("container_ui.show_notice", &show_notice, {"container_ui.show_containers"},
                                           {}, write_views));
}

}  // namespace retreat::modules_container_ui
