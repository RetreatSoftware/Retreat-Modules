// The market window, listing, buying and taking back, the clock and the panel (port of `shop.rs`).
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
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::modules_market {

namespace {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandOutcome;
using api::CommandResult;
using api::Entity;
using api::World;
using gameplay_api::AccountId;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;

// The most rows the market window grows to.
constexpr std::uint32_t max_rows = 30;

struct StoredListing {
    Listing listing;
    engine_store::StoredRecord record;
};

engine_store::RecordKey market_key(World& world, std::string part) {
    return engine_store::RecordKey{.owner = market_record_owner(world.resource<gameplay_api::GameWorld>()),
                                   .part = std::move(part)};
}

engine_store::RecordKey listing_key(World& world, ItemUid uid) {
    return market_key(world, listing_part(uid));
}

// One listing's record now (empty: gone, or no records here).
std::expected<std::optional<StoredListing>, std::string> read_listing(World& world, ItemUid uid) {
    const auto* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return std::nullopt;
    }
    const engine_store::RecordKey key = listing_key(world, uid);
    auto record = store->read(key);
    if (!record) {
        return std::unexpected(record.error().message);
    }
    if (!*record) {
        return std::nullopt;
    }
    if (const auto version = (*record)->check_not_newer_than(key, listing_record_version); !version) {
        return std::unexpected(version.error().message);
    }
    auto listing = listing_from_record((*record)->data);
    if (!listing) {
        return std::unexpected(listing.error());
    }
    return StoredListing{.listing = std::move(*listing), .record = std::move(**record)};
}

// Every listing of this world's market with its record, by uid (none without records). One that cannot be read is
// left out and logged.
std::expected<std::vector<StoredListing>, std::string> read_listings(World& world) {
    std::vector<StoredListing> found;
    const auto* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return found;
    }
    const auto parts = store->parts(market_record_owner(world.resource<gameplay_api::GameWorld>()));
    if (!parts) {
        return std::unexpected(parts.error().message);
    }
    std::vector<std::pair<std::uint64_t, std::string>> by_uid;
    for (const std::string& part : *parts) {
        if (const std::optional<ItemUid> uid = listing_uid(part)) {
            by_uid.emplace_back(uid->value, part);
        }
    }
    std::ranges::stable_sort(by_uid);
    found.reserve(by_uid.size());
    for (const auto& [uid, part] : by_uid) {
        const engine_store::RecordKey key = market_key(world, part);
        auto record = store->read(key);
        if (!record) {
            return std::unexpected(record.error().message);
        }
        if (!*record) {
            continue;
        }
        if (const auto version = (*record)->check_not_newer_than(key, listing_record_version); !version) {
            return std::unexpected(version.error().message);
        }
        auto listing = listing_from_record((*record)->data);
        if (!listing) {
            std::cerr << "error: market listing " << part << " cannot be read: " << listing.error() << "; left out\n";
        } else if (listing->item.uid.value != uid) {
            std::cerr << "error: market listing " << part << ": its item has another uid; left out\n";
        } else {
            found.push_back(StoredListing{.listing = std::move(*listing), .record = std::move(**record)});
        }
    }
    return found;
}

// Whether `body` stands at a market spot in a safe area.
bool at_market(World& world, Entity body) {
    const auto* transform = world.try_get<const api::Transform>(body);
    if (transform == nullptr) {
        return false;
    }
    const auto feet = world.resource<gameplay_api::CharacterSize>().feet(transform->translation);
    return gameplay_api::in_safe_area(world, body) &&
           world.resource<gameplay_api::ServiceSpots>().near(market_spot_kind, feet);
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

// Makes the market window `id` of a viewer of `account` show the listings it may see now: copies stay while their
// listing does (moved if the arrangement changed), new listings get copies, gone ones lose theirs.
std::expected<void, std::string> show_listings(World& world, const ContainerId& id, PlayerId player,
                                               const AccountId& account) {
    const std::uint64_t now = world.resource<MarketClock>().now();
    const std::uint32_t columns = world.resource<MarketConfig>().columns;
    auto listings = read_listings(world);
    if (!listings) {
        return std::unexpected(listings.error());
    }
    std::vector<Listing> shown;
    std::vector<gameplay_api::GridItem> items;
    for (StoredListing& stored : *listings) {
        if (listing_offered(stored.listing, now)) {
            items.push_back(stored.listing.item);
            shown.push_back(std::move(stored.listing));
        }
    }
    const gameplay_api::ArrangedItems arranged = gameplay_api::arrange_items(items, columns, 1, max_rows);
    // The copies there are now, by listing (collected first: the changes below would end the walk).
    std::vector<std::pair<Entity, ItemUid>> copies;
    world.for_each_named_in_name_order<const ListingCopy, const gameplay_api::ItemPlace>(
        [&](Entity entity, const ListingCopy& copy, const gameplay_api::ItemPlace& place) {
            if (place.container == id && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity)) {
                copies.emplace_back(entity, copy.listing);
            }
        });
    for (const auto& [entity, listed] : copies) {
        const bool still =
            std::ranges::any_of(shown, [listed](const Listing& listing) { return listing.item.uid == listed; });
        if (!still) {
            world.add<api::RemoveNetEntity>(entity);
        }
    }
    // The window has room for max_rows rows: listings past them are not arranged, so not shown.
    for (std::size_t index = 0; index < arranged.items.size(); ++index) {
        const Listing& listing = shown[index];
        const gameplay_api::ArrangedItem& spot = arranged.items[index];
        const gameplay_api::ItemPlace place{.container = id, .x = spot.at.x, .y = spot.at.y, .rotated = spot.rotated};
        const bool own = listing.seller_account == account;
        const gameplay_api::ShopPrice price{
            .gold = listing.price,
            .note = own ? std::string("Your listing (drag out: take back)") : "Sold by " + listing.seller_name};
        const auto found = std::ranges::find(copies, listing.item.uid, &std::pair<Entity, ItemUid>::second);
        if (found != copies.end()) {
            const auto* old_place = world.try_get<const gameplay_api::ItemPlace>(found->first);
            if (old_place == nullptr || !(*old_place == place)) {
                world.add<gameplay_api::ItemPlace>(found->first, place);
            }
            const auto* old_price = world.try_get<const gameplay_api::ShopPrice>(found->first);
            if (old_price == nullptr || !(*old_price == price)) {
                world.add<gameplay_api::ShopPrice>(found->first, price);
            }
            continue;
        }
        gameplay_api::GridItem item = listing.item;
        item.uid = gameplay_api::allocate_display_uid(world);
        const Entity copy =
            gameplay_api::spawn_item(world, gameplay_api::PlacedItem{.item = std::move(item), .place = place}, player);
        world.add<gameplay_api::ShopPrice>(copy, price);
        world.add<ListingCopy>(copy, ListingCopy{.listing = listing.item.uid});
    }
    if (const auto entity = gameplay_api::container_entity(world, id)) {
        const auto layout = gameplay_api::ContainerLayout::grid(columns, arranged.rows, 0);
        if (!(world.get<gameplay_api::ItemContainer>(*entity).layout == layout)) {
            world.get<gameplay_api::ItemContainer>(*entity).layout = layout;
        }
    }
    return {};
}

std::expected<void, std::string> open(World& world, PlayerId player, Entity body, const PlayingCharacter& playing) {
    if (!at_market(world, body)) {
        return std::unexpected("walk up to the market in the city");
    }
    const ContainerId id = gameplay_api::container_id(ContainerKind::Market, playing.id);
    if (gameplay_api::container_entity(world, id)) {
        return {};
    }
    const MarketConfig config = world.resource<MarketConfig>();
    const Entity window = gameplay_api::spawn_container(
        world,
        gameplay_api::ItemContainer{.id = id,
                                    .kind = ContainerKind::Market,
                                    .title = "Market",
                                    .layout = gameplay_api::ContainerLayout::grid(config.columns, 1, 0),
                                    .character = playing.id,
                                    .only_in_safe_area = true,
                                    .drop_command = "market.offer",
                                    // Not saved (display copies): no record.
                                    .record_owner = {},
                                    .record_part = {}},
        player, std::nullopt);
    world.add<gameplay_api::ContainerFooter>(
        window, gameplay_api::ContainerFooter{.text = std::format("Drop here to list ({}% fee)", config.fee_percent)});
    world.add<MarketPurchases>(window);
    return show_listings(world, id, player, playing.account);
}

std::expected<void, std::string> list(World& world, const CommandArgs& args, ItemUid uid, std::uint64_t price) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error().message);
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected("you are not playing a character");
    }
    const PlayingCharacter seller = playing->character;
    if (!at_market(world, playing->entity)) {
        return std::unexpected("walk up to the market in the city");
    }
    const MarketConfig config = world.resource<MarketConfig>();
    if (price == 0 || price > config.max_price) {
        return std::unexpected(std::format("a price is 1 to {} gold", config.max_price));
    }
    const auto placed = gameplay_api::placed_item(world, uid);
    if (!placed) {
        return std::unexpected(std::format("there is no item {}", uid.value));
    }
    if (placed->place.container != gameplay_api::container_id(ContainerKind::Bag, seller.id)) {
        return std::unexpected("list from your bag");
    }
    if (placed->item.base == config.gold_base) {
        return std::unexpected("gold cannot be listed");
    }
    const auto listings = read_listings(world);
    if (!listings) {
        return std::unexpected(listings.error());
    }
    const auto mine = static_cast<std::size_t>(std::ranges::count_if(
        *listings, [&](const StoredListing& stored) { return stored.listing.seller_character == seller.id; }));
    if (mine >= config.max_listings) {
        return std::unexpected(std::format("you have {} listings already (at most {})", mine, config.max_listings));
    }
    const auto timestep = world.resource<api::FixedTime>().timestep_ns();
    const double lasts = static_cast<double>(gameplay_api::ticks_from_seconds(config.listing_seconds, timestep)) *
                         (static_cast<double>(timestep) / 1e9);
    const Listing listing{.item = placed->item,
                          .seller_account = seller.account,
                          .seller_character = seller.id,
                          .seller_name = seller.name,
                          .price = price,
                          .expires_at = world.resource<MarketClock>().now() + static_cast<std::uint64_t>(lasts)};
    const engine_store::RecordKey key = listing_key(world, uid);
    // The fee: carried gold first, the safe balance for the rest, in the same batch.
    auto payment = gameplay_api::pay_gold(world, seller, listing_fee(price, config.fee_percent), config.gold_base);
    if (!payment) {
        return std::unexpected(payment.error().message);
    }
    gameplay_api::ItemTransaction transaction;
    transaction.records.put = {{.key = key, .version = listing_record_version, .data = listing_record(listing)}};
    transaction.records.expect_unchanged.push_back(
        gameplay_api::ExtraRecordExpectation{.key = key, .seen = std::nullopt});
    gameplay_api::merge_records(transaction.records, std::move(payment->records));
    transaction.remove = {uid};
    transaction.remove.insert(transaction.remove.end(), payment->taken.removed.begin(), payment->taken.removed.end());
    transaction.put = std::move(payment->taken.shrunk);
    const auto applied = gameplay_api::apply_item_transaction(world, *player, std::move(transaction));
    if (!applied) {
        return std::unexpected(applied.error().message);
    }
    if (payment->new_balance) {
        gameplay_api::show_balance(world, seller.account, *payment->new_balance);
    }
    // The seller's own window shows it at once.
    const ContainerId window = gameplay_api::container_id(ContainerKind::Market, seller.id);
    if (gameplay_api::container_entity(world, window)) {
        return show_listings(world, window, *player, seller.account);
    }
    return {};
}

std::expected<void, std::string> buy(World& world, PlayerId player, Entity body, const PlayingCharacter& buyer,
                                     const gameplay_api::ShopTakeRequested& take) {
    if (take.to != gameplay_api::container_id(ContainerKind::Bag, buyer.id)) {
        return std::unexpected("drag it into your bag");
    }
    if (!at_market(world, body)) {
        return std::unexpected("walk up to the market in the city");
    }
    const auto copy = gameplay_api::named_entity(world, gameplay_api::item_entity_name(take.copy));
    if (!copy) {
        return std::unexpected("that is gone");
    }
    const auto* listed = world.try_get<const ListingCopy>(*copy);
    if (listed == nullptr) {
        return std::unexpected("that is not a listing");
    }
    const ItemUid uid = listed->listing;
    auto stored = read_listing(world, uid);
    if (!stored) {
        return std::unexpected(stored.error());
    }
    if (!*stored) {
        return std::unexpected("someone else bought that");
    }
    const Listing listing = (*stored)->listing;
    const engine_store::RecordKey key = listing_key(world, uid);
    gameplay_api::ExtraRecords also;
    also.expect_unchanged.push_back(
        gameplay_api::ExtraRecordExpectation{.key = key, .seen = std::move((*stored)->record)});
    also.remove = {key};
    const gameplay_api::DropCell at{.x = take.x, .y = take.y, .rotated = take.rotated};
    const std::string gold_base = world.resource<MarketConfig>().gold_base;
    const bool own = listing.seller_account == buyer.account;
    std::uint64_t seller_now = 0;
    if (!own) {
        if (world.resource<MarketClock>().now() >= listing.expires_at) {
            return std::unexpected("that listing has ended");
        }
        // The whole price goes to the seller (the fee was paid when listing).
        auto seller = gameplay_api::read_balance(world, listing.seller_account);
        if (!seller) {
            return std::unexpected(seller.error().message);
        }
        seller_now = seller->balance + listing.price;
        gameplay_api::merge_records(
            also, gameplay_api::balance_change(listing.seller_account, std::move(seller->record), seller_now));
    }
    // Taking one's own listing back is free (the balance is not touched, so no record is written twice).
    const auto paid = gameplay_api::buy_into_bag(world, player, buyer,
                                                 gameplay_api::Purchase{.item = listing.item,
                                                                        .at = at,
                                                                        .price = own ? 0 : listing.price,
                                                                        .gold_base = gold_base,
                                                                        .also = std::move(also)});
    if (!paid) {
        return std::unexpected(paid.error().message);
    }
    if (!own) {
        count_purchase(world, take.from, uid);
        // A seller playing here sees the proceeds at once (offline: at the next login).
        gameplay_api::show_balance(world, listing.seller_account, seller_now);
    }
    return {};
}

// Every open market window and its viewer.
std::vector<std::pair<ContainerId, gameplay_api::PlayerCharacter>> open_windows(World& world) {
    std::vector<gameplay_api::ItemContainer> open_containers;
    world.for_each_named_in_name_order<const gameplay_api::ItemContainer>(
        [&](Entity entity, const gameplay_api::ItemContainer& container) {
            if (container.kind == ContainerKind::Market && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity)) {
                open_containers.push_back(container);
            }
        });
    const std::vector<gameplay_api::PlayerCharacter> playing = gameplay_api::playing_characters(world);
    std::vector<std::pair<ContainerId, gameplay_api::PlayerCharacter>> windows;
    for (const gameplay_api::ItemContainer& container : open_containers) {
        for (const gameplay_api::PlayerCharacter& character : playing) {
            if (character.character.id == container.character) {
                windows.emplace_back(container.id, character);
                break;
            }
        }
    }
    return windows;
}

void report_window(const gameplay_api::CharacterId& character, const std::expected<void, std::string>& shown) {
    if (!shown) {
        std::cerr << "error: market window of " << character.value << ": " << shown.error() << '\n';
    }
}

// Every listing that ended goes back to its seller account's town chest.
void return_ended_listings(World& world) {
    const std::uint64_t now = world.resource<MarketClock>().now();
    auto listings = read_listings(world);
    if (!listings) {
        std::cerr << "error: the market cannot be read: " << listings.error() << '\n';
        return;
    }
    for (StoredListing& stored : *listings) {
        if (listing_offered(stored.listing, now)) {
            continue;
        }
        const engine_store::RecordKey key = listing_key(world, stored.listing.item.uid);
        gameplay_api::ExtraRecords also;
        also.expect_unchanged.push_back(
            gameplay_api::ExtraRecordExpectation{.key = key, .seen = std::move(stored.record)});
        also.remove = {key};
        const auto delivered = gameplay_api::deliver_to_town_chest(
            world, PlayerId{.value = 0}, stored.listing.seller_account, stored.listing.item, std::move(also));
        if (!delivered) {
            // Tried again at the next check (nothing moved).
            std::cerr << "warning: the ended listing of item " << stored.listing.item.uid.value
                      << " cannot go back yet: " << delivered.error().message << '\n';
        }
    }
}

// This machine's player's body and market window id.
std::optional<std::pair<Entity, ContainerId>> own_window(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::nullopt;
    }
    return std::pair{playing->entity, gameplay_api::container_id(ContainerKind::Market, playing->character.id)};
}

// (base, price) of every copy in this machine's market window.
std::expected<std::vector<std::pair<std::string, std::uint64_t>>, api::CommandError> shown_copies(
    World& world, const CommandArgs& args) {
    const auto window = own_window(world);
    if (!window) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    if (!gameplay_api::container_entity(world, window->second)) {
        return std::unexpected(args.failure("the market window is not open"));
    }
    std::vector<std::pair<std::string, std::uint64_t>> found;
    for (const gameplay_api::PlacedItem& placed : gameplay_api::container_items(world, window->second)) {
        std::uint64_t gold = 0;
        if (const auto entity = gameplay_api::named_entity(world, gameplay_api::item_entity_name(placed.item.uid))) {
            if (const auto* price = world.try_get<const gameplay_api::ShopPrice>(*entity)) {
                gold = price->gold;
            }
        }
        found.emplace_back(placed.item.base, gold);
    }
    return found;
}

std::string listed_text(const std::vector<std::pair<std::string, std::uint64_t>>& shown) {
    std::string text = "[";
    for (const auto& [base, gold] : shown) {
        text += std::format("{}{} at {}", text.size() > 1 ? ", " : "", base, gold);
    }
    return text + "]";
}

void check(const std::expected<void, std::string>& done) {
    if (!done) {
        throw api::FatalError(done.error());
    }
}

}  // namespace

// Every tick where the game is decided: the market clock runs, is read once and saved now and then.
void run_clock(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const engine_store::RecordKey key = market_key(world, std::string(clock_part));
    auto& clock = world.resource<MarketClock>();
    auto* store = world.try_resource<engine_store::RecordStore>();
    if (!clock.loaded) {
        std::uint64_t saved = 0;
        if (store != nullptr) {
            const auto record = store->read(key);
            if (record && *record && (*record)->data.contains("seconds") &&
                (*record)->data.at("seconds").is_number_unsigned()) {
                saved = (*record)->data.at("seconds").get<std::uint64_t>();
            }
        }
        clock.loaded = true;
        clock.seconds = static_cast<double>(saved);
        clock.saved_at = clock.seconds;
    }
    clock.seconds += static_cast<double>(world.resource<api::FixedTime>().timestep_ns()) / 1e9;
    if (clock.seconds - clock.saved_at < static_cast<double>(world.resource<MarketConfig>().clock_save_seconds)) {
        return;
    }
    clock.saved_at = clock.seconds;
    if (store == nullptr) {
        return;
    }
    engine_store::Json data = engine_store::Json::object();
    data["seconds"] = clock.now();
    if (const auto put = store->put(key, listing_record_version, std::move(data)); !put) {
        std::cerr << "error: the market clock cannot be saved: " << put.error().message << '\n';
    }
}

CommandResult open_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, "market.open")) {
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
    if (!gameplay_api::route_request(world, "market.close")) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    if (const auto playing = gameplay_api::playing_body(world, *player)) {
        gameplay_api::remove_container(world, gameplay_api::container_id(ContainerKind::Market, playing->character.id));
    }
    return CommandOutcome::proceed();
}

// `market.price <gold>` (the price field): this machine's listing price.
CommandResult price_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto gold = args.parse<std::uint64_t>(0, "price in gold");
    if (!gold) {
        return std::unexpected(gold.error());
    }
    world.resource<MarketListingPrice>().gold = *gold;
    return CommandOutcome::proceed();
}

// `market.offer <uid> <x> <y> <0|1>`: a bag item dropped on the market window; lists it at this machine's listing
// price.
CommandResult offer_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(4); !count) {
        return std::unexpected(count.error());
    }
    const auto uid = args.parse<std::uint64_t>(0, "item uid");
    if (!uid) {
        return std::unexpected(uid.error());
    }
    const std::optional<std::uint64_t> price = world.resource<MarketListingPrice>().gold;
    if (!price) {
        const auto player = gameplay_api::actor(world, args);
        if (!player) {
            return std::unexpected(player.error());
        }
        if (const auto playing = gameplay_api::playing_body(world, *player)) {
            gameplay_api::show_item_notice(world, playing->entity, "type a price and press Enter first");
        }
        return CommandOutcome::proceed();
    }
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            world.resource<api::NetInputQueue>().push(std::format("market.list {} {}", *uid, *price));
            return CommandOutcome::proceed();
        case gameplay_api::Route::Ignore:
            return CommandOutcome::proceed();
        case gameplay_api::Route::Decide:
            break;
    }
    return answer(world, args, list(world, args, ItemUid{.value = *uid}, *price));
}

CommandResult list_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto uid = args.parse<std::uint64_t>(0, "item uid");
    if (!uid) {
        return std::unexpected(uid.error());
    }
    const auto price = args.parse<std::uint64_t>(1, "price in gold");
    if (!price) {
        return std::unexpected(price.error());
    }
    if (!gameplay_api::route_request(world, std::format("market.list {} {}", *uid, *price))) {
        return CommandOutcome::proceed();
    }
    return answer(world, args, list(world, args, ItemUid{.value = *uid}, *price));
}

// Buys (or takes back) every market copy dragged into a bag this tick.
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
        if (take.from != gameplay_api::container_id(ContainerKind::Market, playing->character.id)) {
            continue;
        }
        const auto result = buy(world, take.player, playing->entity, playing->character, take);
        // The window follows the records at once (the listing is gone, or another buyer had it).
        report_window(playing->character.id, show_listings(world, take.from, take.player, playing->character.account));
        if (result) {
            gameplay_api::clear_item_notice(world, playing->entity);
        } else {
            gameplay_api::show_item_notice(world, playing->entity, result.error());
        }
    }
}

// Market windows close when their character walks away or stops playing.
void close_when_away(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    gameplay_api::close_orphan_containers(world, ContainerKind::Market);
    for (const auto& [id, character] : open_windows(world)) {
        const auto body = gameplay_api::playing_body(world, character.player);
        if (!body || !at_market(world, body->entity)) {
            gameplay_api::remove_container(world, id);
        }
    }
}

// Every MarketConfig::refresh_seconds: ended listings go back, open market windows are read again.
void refresh_windows(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    const std::uint32_t every = gameplay_api::ticks_from_seconds(world.resource<MarketConfig>().refresh_seconds,
                                                                 world.resource<api::FixedTime>().timestep_ns());
    std::uint64_t& ticks = world.resource<RefreshTicks>().count;
    ++ticks;
    if (ticks % std::max<std::uint64_t>(every, 1) != 0) {
        return;
    }
    return_ended_listings(world);
    for (const auto& [id, character] : open_windows(world)) {
        report_window(character.character.id, show_listings(world, id, character.player, character.character.account));
    }
}

// The panel shows at a market spot (Open while closed, Close while open).
void show_panel_at_market(World& world) {
    bool near = false;
    bool open = false;
    bool busy = false;
    if (const auto window = own_window(world)) {
        near = at_market(world, window->first);
        open = gameplay_api::container_entity(world, window->second).has_value();
        // While another service window is open (a trade, a chest) it steps aside unless its own window is open, so the
        // windows fit below the top-right panels in a short view.
        if (const auto* playing = world.try_get<const PlayingCharacter>(window->first)) {
            busy = gameplay_api::other_service_window_open(world, playing->id, ContainerKind::Market);
        }
    }
    const bool visible = near && (open || !busy);
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(panel_id) != visible) {
        check(panels.set_visible(panel_id, visible));
    }
    for (const auto& [entry, wanted] : {std::pair<const char*, bool>{"open", !open}, {"close", open}}) {
        const std::vector<api::UiButtonEntry> entries = panels.visible_entries(panel_id);
        const bool shown = std::ranges::any_of(
            entries, [&entry](const api::UiButtonEntry& shown_entry) { return shown_entry.id == entry; });
        if (shown != wanted) {
            check(wanted ? panels.show_entry(panel_id, entry) : panels.hide_entry(panel_id, entry));
        }
    }
}

CommandResult assert_listings_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "count");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto shown = shown_copies(world, args);
    if (!shown) {
        return std::unexpected(shown.error());
    }
    if (shown->size() == *expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(
        std::format("the market shows {} listings ({}), expected {}", shown->size(), listed_text(*shown), *expected)));
}

CommandResult assert_listed_command(World& world, const CommandArgs& args) {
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
    const auto shown = shown_copies(world, args);
    if (!shown) {
        return std::unexpected(shown.error());
    }
    if (std::ranges::find(*shown, std::pair{*base, *gold}) != shown->end()) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("the market shows {}, not `{}` at {}", listed_text(*shown), *base, *gold)));
}

}  // namespace retreat::modules_market
