// Tests of the container UI (port of crates/retreat_module_container_ui/tests/container_ui/main.rs): what a window
// shows (items, tooltips, footers, slots), opening and closing, a chest opening the windows by itself, and only this
// machine's character's containers. Drawing and dragging are the engine's.
//
// Rust tests replaced:
//   a_window_shows_items_with_icons_counts_and_tooltips                      ->
//   AWindowShowsItemsWithIconsCountsAndTooltips a_shop_copy_shows_its_price_and_the_owner_footer_replaces_the_default
//   -> AShopCopyShowsItsPrice... shops_and_trades_open_the_windows_and_an_idle_trade_offer_hides          ->
//   ShopsAndTradesOpenTheWindows... the_equipment_window_has_one_slot_per_equipment_slot                     ->
//   TheEquipmentWindowHasOneSlotPerEquipmentSlot
//   windows_open_on_request_show_only_this_characters_containers_and_open_for_a_chest -> WindowsOpenOnRequest...
//   escape_closes_the_windows_and_never_opens_them                           -> EscapeClosesTheWindowsAndNeverOpensThem
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "retreat_engine_api/analog_input.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_container_ui/module.hpp"

namespace retreat::modules_container_ui {
namespace {

using gameplay_api::ContainerKind;
using gameplay_api::ContainerLayout;
using gameplay_api::ItemContainer;
using gameplay_api::PlacedItem;

gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase sword;
    sword.id = "greatsword";
    sword.name = "Greatsword";
    sword.size = gameplay_api::UVec2{1, 4};
    sword.slots = {gameplay_api::EquipSlot::MainHand};
    sword.two_handed = true;
    sword.max_stack = 1;
    sword.rollable = true;
    sword.affix_pool = {"strength"};
    sword.icon = "icons/greatsword.png";
    sword.color = {0.5F, 0.5F, 0.5F};
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = gameplay_api::UVec2{1, 1};
    gold.max_stack = 500;
    gold.color = {0.9F, 0.8F, 0.2F};
    gameplay_api::GridItemCatalog data;
    data.bases = {sword, gold};
    data.rarities = {gameplay_api::ItemRarity{
        .id = "rare", .name = "Rare", .weight = 1, .affixes = {1, 1}, .color = {1.0F, 0.9F, 0.2F}}};
    data.affixes = {
        gameplay_api::ItemAffix{.id = "strength", .text = "+{} strength", .min = 1, .max = 3, .per_level = 1}};
    return data;
}

ItemContainer container(ContainerKind kind, const std::string& character, ContainerLayout layout) {
    const gameplay_api::CharacterId id{.value = character};
    return ItemContainer{.id = gameplay_api::container_id(kind, id),
                         .kind = kind,
                         .title = std::string(gameplay_api::word(kind)),
                         .layout = layout,
                         .character = id,
                         .only_in_safe_area = false,
                         .drop_command = std::string(gameplay_api::word(kind)) + ".put",
                         .record_owner = "character/x",
                         .record_part = "x"};
}

ItemContainer bag(const std::string& character) {
    return container(ContainerKind::Bag, character, ContainerLayout::grid(6, 4, 0));
}

PlacedItem placed(std::uint64_t uid, const std::string& base, std::uint32_t quantity, std::uint32_t level,
                  const ItemContainer& in) {
    const gameplay_api::GridItemCatalog data = catalog();
    gameplay_api::GridItem item;
    item.uid = {.value = uid};
    item.base = base;
    item.rarity = "rare";
    if (base != "gold") {
        item.affixes = {gameplay_api::RolledAffix{.affix = "strength", .value = 4}};
    }
    item.level_requirement = level;
    item.quantity = quantity;
    item.size = data.base(base)->size;
    return PlacedItem{.item = item, .place = {.container = in.id, .x = 1, .y = 0, .rotated = true}};
}

ViewFacts facts_of(std::uint32_t level, std::optional<std::uint64_t> balance) {
    ViewFacts facts;
    facts.level = level;
    facts.balance = balance;
    return facts;
}

std::vector<std::string> texts(const std::vector<engine_api::UiTooltipLine>& lines) {
    std::vector<std::string> out;
    out.reserve(lines.size());
    for (const auto& line : lines) {
        out.push_back(line.text);
    }
    return out;
}

TEST(ContainerUiView, AWindowShowsItemsWithIconsCountsAndTooltips) {
    const ItemContainer in = bag("ada-1");
    const std::vector<PlacedItem> items = {placed(7, "greatsword", 1, 5, in), placed(8, "gold", 120, 0, in)};
    const engine_api::UiGridView view = container_view(catalog(), ContainerUiConfig{}, in, items, facts_of(3, 40));
    EXPECT_EQ(view.drop_command, "bag.put");
    EXPECT_EQ(view.footer, "Gold carried: 120   Safe balance: 40");
    const engine_api::UiGridItem* sword = view.item("7");
    ASSERT_NE(sword, nullptr);
    EXPECT_TRUE(sword->rotated);
    EXPECT_EQ(sword->image, std::optional<std::string>("icons/greatsword.png"));
    EXPECT_EQ(sword->label, "") << "an item with an icon needs no name";
    EXPECT_EQ(texts(sword->tooltip), (std::vector<std::string>{"Greatsword", "Rare - Main hand", "+4 strength",
                                                               "Two-handed", "Requires level 5"}));
    const engine_api::UiGridView reached =
        container_view(catalog(), ContainerUiConfig{}, in, items, facts_of(5, std::nullopt));
    EXPECT_NE(sword->tooltip[4].color, reached.item("7")->tooltip[4].color)
        << "the requirement is red only while the level is below it";
    const engine_api::UiGridItem* gold = view.item("8");
    ASSERT_NE(gold, nullptr);
    EXPECT_EQ(gold->label, "120");
    const auto lines = texts(gold->tooltip);
    EXPECT_NE(std::ranges::find(lines, "120 of 500"), lines.end());
}

TEST(ContainerUiView, AShopCopyShowsItsPriceAndTheOwnerFooterReplacesTheDefault) {
    const ItemContainer vendor = container(ContainerKind::Vendor, "ada-1", ContainerLayout::grid(6, 4, 0));
    const std::vector<PlacedItem> items = {placed(gameplay_api::display_uid_base, "greatsword", 1, 1, vendor)};
    const engine_api::UiGridView view =
        container_view(catalog(), ContainerUiConfig{}, vendor, items,
                       ViewFacts{.level = 5,
                                 .balance = std::nullopt,
                                 .footer = "Paying with carried gold",
                                 .prices = {{gameplay_api::ItemUid{.value = gameplay_api::display_uid_base},
                                             gameplay_api::ShopPrice{.gold = 90, .note = "sold by Bob"}}}});
    EXPECT_EQ(view.footer, "Paying with carried gold");
    const auto lines = texts(view.item(std::to_string(gameplay_api::display_uid_base))->tooltip);
    EXPECT_NE(std::ranges::find(lines, "Price: 90 gold"), lines.end());
    EXPECT_NE(std::ranges::find(lines, "sold by Bob"), lines.end());
}

TEST(ContainerUiView, ShopsAndTradesOpenTheWindowsAndAnIdleTradeOfferHides) {
    EXPECT_TRUE(opens_windows(ContainerKind::Vendor));
    EXPECT_TRUE(opens_windows(ContainerKind::Market));
    EXPECT_TRUE(opens_windows(ContainerKind::TradeView));
    EXPECT_FALSE(opens_windows(ContainerKind::TradeOffer));
    EXPECT_FALSE(opens_windows(ContainerKind::Bag));
    EXPECT_FALSE(window_wanted(ContainerKind::TradeOffer, 0, false));
    EXPECT_TRUE(window_wanted(ContainerKind::TradeOffer, 0, true));
    EXPECT_TRUE(window_wanted(ContainerKind::TradeOffer, 2, false)) << "a leftover offer shows";
    EXPECT_TRUE(window_wanted(ContainerKind::Bag, 0, false));
}

TEST(ContainerUiView, TheEquipmentWindowHasOneSlotPerEquipmentSlot) {
    const ItemContainer equipment = container(ContainerKind::Equipment, "ada-1", ContainerLayout::equipment());
    const engine_api::UiGridView view =
        container_view(catalog(), ContainerUiConfig{}, equipment, {}, facts_of(2, std::nullopt));
    if (!view.slots.has_value()) {
        FAIL() << "view.slots is empty";
    }
    EXPECT_EQ(view.slots->size(), gameplay_api::equip_slots.size());
    EXPECT_EQ((*view.slots)[gameplay_api::equip_slot_index(gameplay_api::EquipSlot::OffHand)].label, "Off hand");
    EXPECT_TRUE(view.validate().has_value());
    EXPECT_EQ(view.footer, "Level 2");
}

// An app with this machine's player 0 playing `ada-1`.
class Game {
public:
    Game() {
        engine_api::World& world = app.world();
        world.insert_resource(catalog());
        world.insert_resource(engine_api::CursorCapture{});
        install_container_ui(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = gameplay_api::PlayerId{.value = 0};
        const auto body = world.spawn_named("character_ada-1_1");
        EXPECT_TRUE(body.has_value());
        world.add<gameplay_api::PlayerId>(*body, gameplay_api::PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(
            *body,
            gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    }

    void frame() {
        app.run_schedule(engine_api::Schedule::Update);
    }

    void add_container(const std::string& name, const ItemContainer& item) {
        const auto entity = app.world().spawn_named(name);
        if (!entity.has_value()) {
            FAIL() << "entity is empty";
        }
        app.world().add<ItemContainer>(*entity, item);
    }

    [[nodiscard]] std::vector<std::string> shown() {
        std::vector<std::string> ids;
        for (const auto& window : app.world().resource<engine_api::UiGrids>().views()) {
            ids.emplace_back(window.id);
        }
        return ids;
    }

    void ok(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
    }

    engine_api::App app;
};

TEST(ContainerUiModule, WindowsOpenOnRequestShowOnlyThisCharactersContainersAndOpenForAChest) {
    Game game;
    game.add_container("container_bag_ada-1", bag("ada-1"));
    game.add_container("container_bag_bob-1", bag("bob-1"));
    game.frame();
    EXPECT_TRUE(game.shown().empty()) << "closed until asked";
    const auto* panels = game.app.world().try_resource<engine_api::UiPanels>();
    EXPECT_TRUE(panels == nullptr || panels->panel("container_ui") == nullptr)
        << "no Inventory button on the HUD: the I key opens the windows";
    game.app.world().resource<engine_api::CursorCapture>().wanted = true;
    game.ok("container_ui.toggle");
    game.frame();
    EXPECT_EQ(game.shown(), (std::vector<std::string>{"bag"}));
    EXPECT_FALSE(game.app.world().resource<engine_api::CursorCapture>().wanted) << "opening frees the pointer";
    // Escape also runs `input.release_cursor` in the same tick as the close.
    game.ok("container_ui.close");
    game.app.world().resource<engine_api::CursorCapture>().wanted = false;
    game.frame();
    EXPECT_TRUE(game.shown().empty());
    EXPECT_TRUE(game.app.world().resource<engine_api::CursorCapture>().wanted)
        << "closing gives mouse look back when it was on before opening";
    game.add_container("container_chest_ada-1",
                       container(ContainerKind::Chest, "ada-1", ContainerLayout::grid(10, 8, 6)));
    game.frame();
    EXPECT_EQ(game.shown(), (std::vector<std::string>{"bag", "chest"})) << "a chest opens the windows";
}

TEST(ContainerUiModule, EscapeClosesTheWindowsAndNeverOpensThem) {
    Game game;
    const auto& actions = game.app.world().resource<engine_api::InputActions>();
    EXPECT_EQ(actions.keys("container_ui_close"), (std::vector<engine_api::InputKey>{engine_api::InputKey::Escape}));
    EXPECT_EQ(actions.command_line("container_ui_close").value_or(""), "container_ui.close");
    game.ok("container_ui.close");
    EXPECT_FALSE(game.app.world().resource<ContainerWindows>().open);
    game.ok("container_ui.open");
    game.ok("container_ui.close");
    EXPECT_FALSE(game.app.world().resource<ContainerWindows>().open);
}

TEST(ContainerUiModule, ANoticeShowsAtTheBottomForAFewSeconds) {
    Game game;
    game.frame();
    const auto body = game.app.world().find_by_name("character_ada-1_1");
    if (!body.has_value()) {
        FAIL() << "body is empty";
    }
    game.app.world().add<gameplay_api::ItemNotice>(*body,
                                                   gameplay_api::ItemNotice{.text = "needs level 5", .serial = 1});
    game.frame();
    EXPECT_EQ(game.app.world().resource<engine_api::UiHud>().widget(notice_widget_id)->text, "needs level 5");
    game.ok("assert.item_notice needs level 5");
    EXPECT_FALSE(engine_api::run_command_line(game.app.world(), "assert.item_notice nope").has_value());
    game.app.world().resource<engine_api::RealTime>().advance(5'000'000'000);
    game.frame();
    EXPECT_EQ(game.app.world().resource<engine_api::UiHud>().widget(notice_widget_id)->text, "");
}

}  // namespace
}  // namespace retreat::modules_container_ui
