// The shop window, buying, selling, paying and the panel (port of `shop.rs`).
#include <algorithm>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::modules_npc_vendor {

namespace {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandOutcome;
using api::CommandResult;
using api::Entity;
using api::World;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;

// The most rows the shop window grows to.
constexpr std::uint32_t max_rows = 20;

// The footer of the shop window.
constexpr const char* footer_text = "Carried gold first, then the safe balance; drop here to sell";

// Whether `body` stands at a vendor spot in a safe area.
bool at_vendor(World& world, Entity body) {
    const auto* transform = world.try_get<const api::Transform>(body);
    if (transform == nullptr) {
        return false;
    }
    const auto feet = world.resource<gameplay_api::CharacterSize>().feet(transform->translation);
    return gameplay_api::in_safe_area(world, body) &&
           world.resource<gameplay_api::ServiceSpots>().near(vendor_spot_kind, feet);
}

// A refusal is the player's notice (an error only without a playing character).
CommandResult answer(World& world, const CommandArgs& args, const std::expected<void, std::string>& result) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto body = gameplay_api::playing_body(world, *player);
    if (!body) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    if (result) {
        gameplay_api::clear_item_notice(world, body->entity);
    } else {
        gameplay_api::show_item_notice(world, body->entity, result.error());
    }
    return CommandOutcome::proceed();
}

std::expected<void, std::string> open(World& world, PlayerId player, Entity body, const PlayingCharacter& playing) {
    if (!at_vendor(world, body)) {
        return std::unexpected("walk up to the vendor in the city");
    }
    const ContainerId id = gameplay_api::container_id(ContainerKind::Vendor, playing.id);
    if (gameplay_api::container_entity(world, id)) {
        return {};
    }
    const NpcVendorConfig config = world.resource<NpcVendorConfig>();
    const auto& catalog = world.resource<gameplay_api::GridItemCatalog>();
    std::vector<gameplay_api::GridItem> stock;
    for (const StockItem& entry : config.stock) {
        const gameplay_api::ItemBase* base = catalog.base(entry.base);
        if (base == nullptr) {
            continue;
        }
        stock.push_back(gameplay_api::GridItem{.uid = {},
                                               .base = entry.base,
                                               .rarity = entry.rarity,
                                               .affixes = {},
                                               .level_requirement = entry.level,
                                               .quantity = 1,
                                               .size = base->size});
    }
    const gameplay_api::ArrangedItems arranged = gameplay_api::arrange_items(stock, config.columns, 1, max_rows);
    const Entity shop = gameplay_api::spawn_container(
        world,
        gameplay_api::ItemContainer{.id = id,
                                    .kind = ContainerKind::Vendor,
                                    .title = "Vendor",
                                    .layout = gameplay_api::ContainerLayout::grid(config.columns, arranged.rows, 0),
                                    .character = playing.id,
                                    .only_in_safe_area = true,
                                    .drop_command = "vendor.sell",
                                    // Not saved (display copies): no record.
                                    .record_owner = {},
                                    .record_part = {}},
        player, std::nullopt);
    world.add<gameplay_api::ContainerFooter>(shop, gameplay_api::ContainerFooter{.text = footer_text});
    world.add<VendorPurchases>(shop);
    for (const gameplay_api::ArrangedItem& offered : arranged.items) {
        gameplay_api::GridItem item = offered.item;
        item.uid = gameplay_api::allocate_display_uid(world);
        const std::uint64_t price = buy_price(config, item).value_or(0);
        const Entity copy = gameplay_api::spawn_item(
            world,
            gameplay_api::PlacedItem{
                .item = std::move(item),
                .place =
                    gameplay_api::ItemPlace{
                        .container = id, .x = offered.at.x, .y = offered.at.y, .rotated = offered.rotated}},
            player);
        world.add<gameplay_api::ShopPrice>(copy, gameplay_api::ShopPrice{.gold = price, .note = {}});
    }
    return {};
}

std::expected<void, std::string> sell(World& world, const CommandArgs& args, ItemUid uid) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error().message);
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected("you are not playing a character");
    }
    if (!at_vendor(world, playing->entity)) {
        return std::unexpected("walk up to the vendor in the city");
    }
    const auto placed = gameplay_api::placed_item(world, uid);
    if (!placed) {
        return std::unexpected(std::format("there is no item {}", uid.value));
    }
    if (placed->place.container != gameplay_api::container_id(ContainerKind::Bag, playing->character.id)) {
        return std::unexpected("sell from your bag");
    }
    const NpcVendorConfig config = world.resource<NpcVendorConfig>();
    const auto price = sell_price(config, placed->item);
    if (!price) {
        return std::unexpected("the vendor does not buy that");
    }
    const auto read = gameplay_api::read_balance(world, playing->character.account);
    if (!read) {
        return std::unexpected(read.error().message);
    }
    const std::uint64_t new_balance = read->balance + *price;
    gameplay_api::ItemTransaction transaction;
    transaction.remove = {uid};
    transaction.records = gameplay_api::balance_change(playing->character.account, read->record, new_balance);
    const auto applied = gameplay_api::apply_item_transaction(world, *player, std::move(transaction));
    if (!applied) {
        return std::unexpected(applied.error().message);
    }
    gameplay_api::show_balance(world, playing->character.account, new_balance);
    return {};
}

std::expected<void, std::string> buy(World& world, PlayerId player, Entity body, const PlayingCharacter& playing,
                                     const gameplay_api::ShopTakeRequested& take) {
    if (take.to != gameplay_api::container_id(ContainerKind::Bag, playing.id)) {
        return std::unexpected("drag it into your bag to buy it");
    }
    if (!at_vendor(world, body)) {
        return std::unexpected("walk up to the vendor in the city");
    }
    const auto copy = gameplay_api::placed_item(world, take.copy);
    if (!copy) {
        return std::unexpected("that is no longer offered");
    }
    const auto entity = gameplay_api::named_entity(world, gameplay_api::item_entity_name(take.copy));
    if (!entity) {
        return std::unexpected("that is no longer offered");
    }
    const auto* price = world.try_get<const gameplay_api::ShopPrice>(*entity);
    if (price == nullptr) {
        return std::unexpected("that has no price");
    }
    const std::uint64_t gold = price->gold;
    gameplay_api::GridItem item = copy->item;
    const auto uids = gameplay_api::allocate_item_uids(world, 1);
    if (!uids) {
        return std::unexpected(uids.error().message);
    }
    item.uid = uids->front();
    const ItemUid bought = item.uid;
    const auto paid = gameplay_api::buy_into_bag(
        world, player, playing,
        gameplay_api::Purchase{.item = std::move(item),
                               .at = gameplay_api::DropCell{.x = take.x, .y = take.y, .rotated = take.rotated},
                               .price = gold,
                               .gold_base = world.resource<NpcVendorConfig>().gold_base,
                               .also = {}});
    if (!paid) {
        return std::unexpected(paid.error().message);
    }
    count_purchase(world, take.from, bought);
    return {};
}

// This machine's player's body and shop id.
std::optional<std::pair<Entity, ContainerId>> own_shop(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::nullopt;
    }
    return std::pair{playing->entity, gameplay_api::container_id(ContainerKind::Vendor, playing->character.id)};
}

std::expected<ContainerId, api::CommandError> shop_or_fail(World& world, const CommandArgs& args) {
    const auto shop = own_shop(world);
    if (!shop) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    return shop->second;
}

void check(const std::expected<void, std::string>& done) {
    if (!done) {
        throw api::FatalError(done.error());
    }
}

}  // namespace

CommandResult open_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "vendor.open")) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    return answer(world, args, open(world, *player, playing->entity, playing->character));
}

CommandResult close_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "vendor.close")) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    if (const auto playing = gameplay_api::playing_body(world, *player)) {
        gameplay_api::remove_container(world, gameplay_api::container_id(ContainerKind::Vendor, playing->character.id));
    }
    return CommandOutcome::proceed();
}

// `vendor.sell <uid> <x> <y> <0|1>`: a bag item dropped on the shop window.
CommandResult sell_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto uid = args.parse<std::uint64_t>(0, "item uid");
    if (!uid) {
        return std::unexpected(uid.error());
    }
    const auto x = args.parse<std::uint32_t>(1, "x");
    if (!x) {
        return std::unexpected(x.error());
    }
    const auto y = args.parse<std::uint32_t>(2, "y");
    if (!y) {
        return std::unexpected(y.error());
    }
    const auto rotated = args.parse<std::uint8_t>(3, "rotated (0 or 1)");
    if (!rotated) {
        return std::unexpected(rotated.error());
    }
    if (!gameplay_api::route_request(world, std::format("vendor.sell {} {} {} {}", *uid, *x, *y, *rotated))) {
        return CommandOutcome::proceed();
    }
    return answer(world, args, sell(world, args, ItemUid{.value = *uid}));
}

// Buys every shop copy dragged into a bag this tick (see the module docs).
void buy_taken_copies(World& world) {
    const auto taken = gameplay_api::read_messages<gameplay_api::ShopTakeRequested>(world);
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    for (const gameplay_api::ShopTakeRequested& take : taken) {
        const auto playing = gameplay_api::playing_body(world, take.player);
        if (!playing) {
            continue;
        }
        if (take.from != gameplay_api::container_id(ContainerKind::Vendor, playing->character.id)) {
            continue;
        }
        const auto result = buy(world, take.player, playing->entity, playing->character, take);
        if (result) {
            gameplay_api::clear_item_notice(world, playing->entity);
        } else {
            gameplay_api::show_item_notice(world, playing->entity, result.error());
        }
    }
}

// Shops close when their character walks away from the vendor or stops playing.
void close_when_away(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    gameplay_api::close_orphan_containers(world, ContainerKind::Vendor);
    std::vector<gameplay_api::ItemContainer> open_shops;
    world.for_each_named_in_name_order<const gameplay_api::ItemContainer>(
        [&](Entity entity, const gameplay_api::ItemContainer& container) {
            if (container.kind == ContainerKind::Vendor && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity)) {
                open_shops.push_back(container);
            }
        });
    const std::vector<gameplay_api::PlayerCharacter> playing = gameplay_api::playing_characters(world);
    for (const gameplay_api::ItemContainer& shop : open_shops) {
        bool near = false;
        for (const gameplay_api::PlayerCharacter& character : playing) {
            if (character.character.id != shop.character) {
                continue;
            }
            if (const auto body = gameplay_api::playing_body(world, character.player)) {
                near = at_vendor(world, body->entity);
            }
            break;
        }
        if (!near) {
            gameplay_api::remove_container(world, shop.id);
        }
    }
}

// The panel shows at a vendor (Open while the shop is closed, Close while open).
void show_panel_at_vendor(World& world) {
    bool near = false;
    bool open = false;
    bool busy = false;
    if (const auto shop = own_shop(world)) {
        near = at_vendor(world, shop->first);
        open = gameplay_api::container_entity(world, shop->second).has_value();
        // While another service window is open (a trade, a chest) it steps aside unless its own window is open, so the
        // windows fit below the top-right panels in a short view.
        if (const auto* playing = world.try_get<const PlayingCharacter>(shop->first)) {
            busy = gameplay_api::other_service_window_open(world, playing->id, ContainerKind::Vendor);
        }
    }
    const bool visible = near && (open || !busy);
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(panel_id) != visible) {
        check(panels.set_visible(panel_id, visible));
    }
    for (const auto& [entry, wanted] : {std::pair<const char*, bool>{"open", !open}, {"close", open}}) {
        const std::vector<api::UiButtonEntry> shown_entries = panels.visible_entries(panel_id);
        const bool shown = std::ranges::any_of(
            shown_entries, [&entry](const api::UiButtonEntry& shown_entry) { return shown_entry.id == entry; });
        if (shown != wanted) {
            check(wanted ? panels.show_entry(panel_id, entry) : panels.hide_entry(panel_id, entry));
        }
    }
}

CommandResult assert_open_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto id = shop_or_fail(world, args);
    if (!id) {
        return std::unexpected(id.error());
    }
    if (!gameplay_api::container_entity(world, *id)) {
        return std::unexpected(args.failure("the shop is not open"));
    }
    return CommandOutcome::proceed();
}

CommandResult assert_closed_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    const auto id = shop_or_fail(world, args);
    if (!id) {
        return std::unexpected(id.error());
    }
    if (gameplay_api::container_entity(world, *id)) {
        return std::unexpected(args.failure("the shop is open"));
    }
    return CommandOutcome::proceed();
}

// `assert.vendor_price <base> <gold>`.
CommandResult assert_price_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto base = args.parse<std::string>(0, "base");
    if (!base) {
        return std::unexpected(base.error());
    }
    const auto gold = args.parse<std::uint64_t>(1, "gold");
    if (!gold) {
        return std::unexpected(gold.error());
    }
    const auto id = shop_or_fail(world, args);
    if (!id) {
        return std::unexpected(id.error());
    }
    std::vector<std::uint64_t> prices;
    for (const gameplay_api::PlacedItem& placed : gameplay_api::container_items(world, *id)) {
        if (placed.item.base != *base) {
            continue;
        }
        if (const auto entity = gameplay_api::named_entity(world, gameplay_api::item_entity_name(placed.item.uid))) {
            if (const auto* price = world.try_get<const gameplay_api::ShopPrice>(*entity)) {
                prices.push_back(price->gold);
            }
        }
    }
    if (std::ranges::find(prices, *gold) != prices.end()) {
        return CommandOutcome::proceed();
    }
    std::string shown = "[";
    for (const std::uint64_t price : prices) {
        shown += (shown.size() > 1 ? ", " : "") + std::to_string(price);
    }
    shown += "]";
    return std::unexpected(args.failure(std::format("the shop shows `{}` at {}, expected {}", *base, shown, *gold)));
}

}  // namespace retreat::modules_npc_vendor
