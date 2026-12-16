// The market: the listing record and fee rules (pure), and the module on servers sharing one record store: listing with
// its fee in one atomic write, a listing bought while its seller is offline, carried gold first and the balance for the
// rest, taking one's own listing back, ended listings going back to the town chest, two buyers for one listing, and a
// server restart. A hand-made bag stands in for the bag module. Replaces these Rust tests of tests/market/main.rs:
//   a_listing_record_keeps_the_item_the_seller_the_price_and_the_end
//   the_listing_fee_is_a_percent_of_the_price_rounded_up
//   an_offline_sellers_listing_is_bought_and_the_whole_price_waits_in_the_balance
//   carried_gold_pays_first_and_the_balance_covers_the_rest
//   listing_needs_the_market_a_price_the_fee_and_no_gold
//   a_character_has_at_most_max_listings
//   the_offer_drop_lists_at_this_machines_price
//   a_sellers_own_listing_comes_back_free_and_the_fee_stays_paid
//   an_ended_listing_goes_back_to_the_sellers_town_chest_by_itself
//   an_ended_listing_joins_an_open_town_chest_below_its_items
//   two_buyers_on_two_servers_one_gets_it
//   listings_and_the_market_clock_survive_a_restart
//   a_market_purchase_is_heard_once_by_the_buyer
//   taking_an_own_listing_back_is_no_purchase
//   a_market_purchase_is_silent_by_default
//   a_too_loud_purchase_names_its_field
// Beyond the Rust tests: a purchase that loses the race between its read and its write changes nothing.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_module_market/module.hpp"

namespace retreat::modules_market {
namespace {

using engine_store::Json;
using engine_store::RecordKey;
using engine_store::RecordStore;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;
using Stacks = std::vector<std::pair<std::string, std::uint32_t>>;

gameplay_api::ItemBase base_of(const char* id, std::uint32_t w, std::uint32_t h, std::uint32_t max_stack) {
    gameplay_api::ItemBase base;
    base.id = id;
    base.name = id;
    base.size = gameplay_api::UVec2{w, h};
    base.max_stack = max_stack;
    base.color = {0.5F, 0.5F, 0.5F};
    return base;
}

gameplay_api::PlayingCharacter character(const std::string& name) {
    std::string lower = name;
    lower[0] = static_cast<char>(lower[0] - 'A' + 'a');
    return gameplay_api::PlayingCharacter{.id = {.value = lower + "-1"}, .name = name, .account = {.value = lower}};
}

ContainerId bag_of(const std::string& name) {
    return gameplay_api::container_id(ContainerKind::Bag, character(name).id);
}

MarketConfig test_config() {
    MarketConfig config;
    config.fee_percent = 10;
    config.listing_seconds = 2.0F;
    config.clock_save_seconds = 0.5F;
    config.refresh_seconds = 0.1F;
    return config;
}

// A world server "dev" with its records.
class Server {
public:
    explicit Server(RecordStore store = RecordStore::in_memory(), MarketConfig config = test_config()) {
        engine_api::World& world = app.world();
        world.insert_resource(std::move(store));
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        gameplay_api::GridItemCatalog catalog;
        catalog.bases = {base_of("short_sword", 1, 3, 1), base_of("gold", 1, 1, 1000)};
        catalog.rarities = {gameplay_api::ItemRarity{
            .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
        world.insert_resource(std::move(catalog));
        world.insert_resource(std::move(config));
        install_market(app);
        EXPECT_TRUE(app.finish().has_value());
        world.insert_resource(gameplay_api::GameWorld{.id = "dev"});
        world.resource<gameplay_api::ServiceSpots>().spots = {
            gameplay_api::ServiceSpot{.kind = std::string(market_spot_kind), .position = {}, .radius = 2.0F}};
    }

    // `name` playing as `player`, at the market, with a hand-made 4 x 4 bag and `gold` gold.
    engine_api::Entity start(std::uint32_t player, const std::string& name, std::uint32_t gold) {
        engine_api::World& world = app.world();
        const gameplay_api::PlayingCharacter playing = character(name);
        const auto body = world.spawn_named("character_" + playing.id.value + "_1");
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = player});
        world.add<gameplay_api::PlayingCharacter>(*body, playing);
        world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {0.0F, 0.6F, 0.0F}});
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = bag_of(name),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(4, 4, 0),
                                        .character = playing.id,
                                        .only_in_safe_area = false,
                                        .drop_command = "bag.put",
                                        .record_owner = gameplay_api::character_record_owner(playing.id),
                                        .record_part = "bag"},
            PlayerId{.value = player}, std::nullopt);
        if (gold > 0) {
            const auto added = gameplay_api::add_to_container(
                world, PlayerId{.value = player}, bag_of(name),
                gameplay_api::NewItems{.unique = {},
                                       .stack = gameplay_api::StackAmount{.base = "gold", .quantity = gold}},
                {});
            EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        }
        return *body;
    }

    // `name` stops playing: its body and bag leave the world (their records stay).
    void stop(engine_api::Entity body, const std::string& name) {
        gameplay_api::remove_container(app.world(), bag_of(name));
        app.world().despawn(body);
        tick();
    }

    ItemUid give_sword(std::uint32_t player, const std::string& name) {
        const auto added = gameplay_api::add_to_container(
            app.world(), PlayerId{.value = player}, bag_of(name),
            gameplay_api::NewItems{.unique = {gameplay_api::GridItem{.uid = {},
                                                                     .base = "short_sword",
                                                                     .rarity = "common",
                                                                     .affixes = {},
                                                                     .level_requirement = 1,
                                                                     .quantity = 1,
                                                                     .size = {1, 3}}},
                                   .stack = std::nullopt},
            {});
        EXPECT_TRUE(added.has_value());
        return added ? added->front() : ItemUid{};
    }

    void tick(int times = 1) {
        for (int i = 0; i < times; ++i) {
            app.run_fixed_tick();
            for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
                app.world().despawn(entity);
            }
        }
    }

    void run_line(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
    }
    void send(std::uint32_t player, const std::string& line) {
        app.world().insert_resource(engine_api::NetCommandSender{player});
        run_line(line);
        app.world().insert_resource(engine_api::NetCommandSender{});
        tick();
    }

    std::string notice(engine_api::Entity body) {
        const auto* found = app.world().try_get<const gameplay_api::ItemNotice>(body);
        return found != nullptr ? found->text : std::string{};
    }
    Stacks bag(const std::string& name) {
        Stacks found;
        for (const auto& placed : gameplay_api::container_items(app.world(), bag_of(name))) {
            found.emplace_back(placed.item.base, placed.item.quantity);
        }
        std::ranges::sort(found);
        return found;
    }
    std::optional<Json> record(const std::string& owner, const std::string& part) {
        const auto read = app.world().resource<RecordStore>().read(RecordKey{.owner = owner, .part = part});
        EXPECT_TRUE(read.has_value());
        return read && *read ? std::optional<Json>((*read)->data) : std::nullopt;
    }
    std::optional<Json> listing(ItemUid uid) {
        return record("market/dev", listing_part(uid));
    }
    std::optional<std::uint64_t> balance(const std::string& name) {
        const auto read = app.world().resource<RecordStore>().read(gameplay_api::balance_key(character(name).account));
        EXPECT_TRUE(read.has_value());
        if (!read || !*read) {
            return std::nullopt;
        }
        return (*read)->data["balance"].get<std::uint64_t>();
    }
    // The bases in the town chest record of `name`'s account.
    std::vector<std::string> chest(const std::string& name) {
        const auto read =
            app.world().resource<RecordStore>().read(gameplay_api::town_chest_key(character(name).account));
        EXPECT_TRUE(read.has_value());
        std::vector<std::string> bases;
        if (read && *read) {
            for (const auto& item : (*read)->data["items"]) {
                bases.push_back(item["base"].get<std::string>());
            }
        }
        return bases;
    }

    // The copies in `name`'s market window: (copy uid, base, price).
    struct Copy {
        ItemUid uid;
        std::string base;
        std::uint64_t price = 0;
    };
    std::vector<Copy> window(const std::string& name) {
        std::vector<Copy> found;
        const ContainerId id = gameplay_api::container_id(ContainerKind::Market, character(name).id);
        for (const auto& placed : gameplay_api::container_items(app.world(), id)) {
            std::uint64_t price = 0;
            if (const auto entity =
                    gameplay_api::named_entity(app.world(), gameplay_api::item_entity_name(placed.item.uid))) {
                if (const auto* shop = app.world().try_get<const gameplay_api::ShopPrice>(*entity)) {
                    price = shop->gold;
                }
            }
            found.push_back(Copy{.uid = placed.item.uid, .base = placed.item.base, .price = price});
        }
        return found;
    }
    void drag_into_bag(std::uint32_t player, const std::string& name, ItemUid copy) {
        const auto moved =
            gameplay_api::move_item(app.world(), PlayerId{.value = player}, copy, bag_of(name), 2, 0, false);
        EXPECT_TRUE(moved.has_value()) << (moved ? "" : moved.error().message);
        tick();
    }
    // The sound ids asked for since the last call.
    std::vector<std::string> heard() {
        std::vector<std::string> ids;
        auto& events = app.world().resource<engine_api::SoundEvents>();
        ids.reserve(events.requests.size());
        for (const auto& event : events.requests) {
            ids.push_back(event.id);
        }
        events.requests.clear();
        return ids;
    }

    engine_api::App app;
};

// ---- Pure rules ----

TEST(Listing, ARecordKeepsTheItemTheSellerThePriceAndTheEnd) {
    const Listing listing{.item = gameplay_api::GridItem{.uid = {.value = 42},
                                                         .base = "short_sword",
                                                         .rarity = "common",
                                                         .affixes = {{.affix = "strength", .value = 3}},
                                                         .level_requirement = 2,
                                                         .quantity = 1,
                                                         .size = {1, 3}},
                          .seller_account = {.value = "ada"},
                          .seller_character = {.value = "ada-1"},
                          .seller_name = "Ada",
                          .price = 120,
                          .expires_at = 3600};
    const auto read = listing_from_record(listing_record(listing));
    ASSERT_TRUE(read.has_value()) << read.error();
    EXPECT_EQ(*read, listing);
    EXPECT_EQ(listing_part(ItemUid{.value = 42}), "l42");
    EXPECT_EQ(listing_uid("l42"), ItemUid{.value = 42});
    EXPECT_EQ(listing_uid("clock"), std::nullopt);
    EXPECT_EQ(market_record_owner(gameplay_api::GameWorld{.id = "dev"}), "market/dev");
    EXPECT_TRUE(listing_offered(listing, 3599));
    EXPECT_FALSE(listing_offered(listing, 3600)) << "ended";
}

TEST(Listing, TheFeeIsAPercentOfThePriceRoundedUp) {
    EXPECT_EQ(listing_fee(120, 5), 6U);
    EXPECT_EQ(listing_fee(50, 5), 3U) << "2.5 rounds up";
    EXPECT_EQ(listing_fee(1, 5), 1U) << "every listing with a fee costs at least 1";
    EXPECT_EQ(listing_fee(100, 0), 0U);
}

// ---- The module ----

TEST(Market, AnOfflineSellersListingIsBoughtAndTheWholePriceWaitsInTheBalance) {
    Server server;
    const auto ada = server.start(0, "Ada", 20);
    const ItemUid sword = server.give_sword(0, "Ada");
    server.send(0, "market.open");
    server.send(0, "market.list " + std::to_string(sword.value) + " 120");
    EXPECT_EQ(server.notice(ada), "");
    EXPECT_EQ(server.bag("Ada"), (Stacks{{"gold", 8}})) << "the sword left and the 10% fee (12) was paid";
    EXPECT_EQ(server.window("Ada").size(), 1U) << "her own listing shows";
    const auto listed = server.listing(sword);
    if (!listed) {
        FAIL();
    }
    EXPECT_EQ(listed->at("price").get<std::uint64_t>(), 120U);
    EXPECT_EQ(
        server.record("character/ada-1", "bag").value_or(Json{}).at("items")[0].at("quantity").get<std::uint32_t>(),
        8U);
    // Ada logs out; Bob buys with carried gold.
    server.stop(ada, "Ada");
    const auto bob = server.start(1, "Bob", 200);
    server.send(1, "market.open");
    const auto copies = server.window("Bob");
    ASSERT_EQ(copies.size(), 1U);
    EXPECT_EQ(copies[0].base, "short_sword");
    EXPECT_EQ(copies[0].price, 120U);
    server.drag_into_bag(1, "Bob", copies[0].uid);
    EXPECT_EQ(server.notice(bob), "");
    EXPECT_EQ(server.bag("Bob"), (Stacks{{"gold", 80}, {"short_sword", 1}}));
    const auto placed = gameplay_api::placed_item(server.app.world(), sword);
    if (!placed) {
        FAIL() << "the same item";
    }
    EXPECT_EQ(placed->place.container, bag_of("Bob"));
    EXPECT_EQ(server.balance("Ada"), 120U) << "the whole price";
    EXPECT_FALSE(server.listing(sword).has_value());
    EXPECT_TRUE(server.window("Bob").empty());
}

TEST(Market, CarriedGoldPaysFirstAndTheBalanceCoversTheRest) {
    Server server;
    const auto ada = server.start(0, "Ada", 5);
    const ItemUid sword = server.give_sword(0, "Ada");
    server.send(0, "market.list " + std::to_string(sword.value) + " 50");  // The fee (5) from carried gold.
    EXPECT_EQ(server.notice(ada), "");
    EXPECT_TRUE(server.bag("Ada").empty());
    const auto bob = server.start(1, "Bob", 10);
    server.send(1, "market.open");
    const ItemUid copy = server.window("Bob").at(0).uid;
    server.drag_into_bag(1, "Bob", copy);
    EXPECT_EQ(server.notice(bob), "that costs 50 gold; you have 10 carried and 0 safe");
    Json seventy = Json::object();
    seventy["balance"] = 70U;
    ASSERT_TRUE(server.app.world()
                    .resource<RecordStore>()
                    .put(gameplay_api::balance_key(character("Bob").account), 1, seventy)
                    .has_value());
    server.drag_into_bag(1, "Bob", copy);
    EXPECT_EQ(server.notice(bob), "");
    EXPECT_EQ(server.balance("Bob"), 30U) << "10 carried, 40 from the balance";
    EXPECT_EQ(server.balance("Ada"), 50U);
    EXPECT_EQ(server.bag("Bob"), (Stacks{{"short_sword", 1}}));
}

TEST(Market, ListingNeedsTheMarketAPriceTheFeeAndNoGold) {
    Server server;
    const auto ada = server.start(0, "Ada", 50);
    const ItemUid sword = server.give_sword(0, "Ada");
    ItemUid gold;
    for (const auto& placed : gameplay_api::container_items(server.app.world(), bag_of("Ada"))) {
        if (placed.item.base == "gold") {
            gold = placed.item.uid;
        }
    }
    server.send(0, "market.list " + std::to_string(sword.value) + " 0");
    EXPECT_EQ(server.notice(ada), "a price is 1 to 1000000 gold");
    server.send(0, "market.list " + std::to_string(gold.value) + " 10");
    EXPECT_EQ(server.notice(ada), "gold cannot be listed");
    server.send(0, "market.list " + std::to_string(sword.value) + " 1000");
    EXPECT_EQ(server.notice(ada), "that costs 100 gold; you have 50 carried and 0 safe");
    server.app.world().add<engine_api::Transform>(ada, engine_api::Transform{.translation = {10.0F, 0.6F, 0.0F}});
    server.send(0, "market.list " + std::to_string(sword.value) + " 10");
    EXPECT_EQ(server.notice(ada), "walk up to the market in the city");
    EXPECT_EQ(server.bag("Ada").size(), 2U) << "nothing listed";
}

TEST(Market, ACharacterHasAtMostMaxListings) {
    MarketConfig config = test_config();
    config.max_listings = 1;
    Server server(RecordStore::in_memory(), config);
    const auto ada = server.start(0, "Ada", 50);
    const ItemUid first = server.give_sword(0, "Ada");
    const ItemUid second = server.give_sword(0, "Ada");
    server.send(0, "market.list " + std::to_string(first.value) + " 30");
    EXPECT_EQ(server.notice(ada), "");
    server.send(0, "market.list " + std::to_string(second.value) + " 30");
    EXPECT_EQ(server.notice(ada), "you have 1 listings already (at most 1)");
    EXPECT_TRUE(gameplay_api::placed_item(server.app.world(), second).has_value()) << "still in the bag";
}

TEST(Market, TheOfferDropListsAtThisMachinesPrice) {
    Server server;
    const auto ada = server.start(0, "Ada", 10);
    server.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    const ItemUid sword = server.give_sword(0, "Ada");
    const std::string offer = "market.offer " + std::to_string(sword.value) + " 0 0 0";
    server.send(0, offer);
    EXPECT_EQ(server.notice(ada), "type a price and press Enter first");
    server.run_line("market.price 75");
    server.send(0, "market.open");
    server.send(0, offer);
    EXPECT_EQ(server.notice(ada), "");
    server.run_line("assert.market_listed short_sword 75");
    server.run_line("assert.market_listings 1");
    EXPECT_EQ(server.bag("Ada"), (Stacks{{"gold", 2}})) << "the fee was 8";
}

TEST(Market, ASellersOwnListingComesBackFreeAndTheFeeStaysPaid) {
    Server server;
    const auto ada = server.start(0, "Ada", 9);
    const ItemUid sword = server.give_sword(0, "Ada");
    server.send(0, "market.open");
    server.send(0, "market.list " + std::to_string(sword.value) + " 90");
    EXPECT_TRUE(server.bag("Ada").empty()) << "the fee took the 9 gold";
    server.drag_into_bag(0, "Ada", server.window("Ada").at(0).uid);
    EXPECT_EQ(server.notice(ada), "");
    EXPECT_EQ(server.bag("Ada"), (Stacks{{"short_sword", 1}})) << "back, and the fee is not returned";
    EXPECT_EQ(server.balance("Ada"), std::nullopt) << "taking back pays nothing";
}

TEST(Market, AnEndedListingGoesBackToTheSellersTownChestByItself) {
    Server server;
    const auto ada = server.start(0, "Ada", 20);
    const ItemUid sword = server.give_sword(0, "Ada");
    server.send(0, "market.list " + std::to_string(sword.value) + " 90");
    EXPECT_EQ(server.notice(ada), "");
    server.stop(ada, "Ada");  // The listing ends after two seconds of market time.
    server.start(1, "Bob", 500);
    server.send(1, "market.open");
    EXPECT_EQ(server.window("Bob").size(), 1U);
    server.tick(150);
    EXPECT_TRUE(server.window("Bob").empty()) << "no longer offered";
    EXPECT_EQ(server.chest("Ada"), std::vector<std::string>{"short_sword"});
    EXPECT_FALSE(server.listing(sword).has_value()) << "the listing is gone in the same write";
}

TEST(Market, AnEndedListingJoinsAnOpenTownChestBelowItsItems) {
    Server server;
    server.start(0, "Ada", 20);
    const ItemUid sword = server.give_sword(0, "Ada");
    server.send(0, "market.list " + std::to_string(sword.value) + " 90");
    // Ada's chest is open here (a hand-made one at the account's chest record) holding a sword.
    const ContainerId chest = gameplay_api::container_id(ContainerKind::Chest, character("Ada").id);
    gameplay_api::spawn_container(
        server.app.world(),
        gameplay_api::ItemContainer{.id = chest,
                                    .kind = ContainerKind::Chest,
                                    .title = "Town chest",
                                    .layout = gameplay_api::ContainerLayout::grid(10, 8, 6),
                                    .character = character("Ada").id,
                                    .only_in_safe_area = true,
                                    .drop_command = "chest.put",
                                    .record_owner = gameplay_api::town_chest_key(character("Ada").account).owner,
                                    .record_part = std::string(gameplay_api::town_chest_record_part)},
        PlayerId{.value = 0}, std::nullopt);
    const ItemUid kept = server.give_sword(0, "Ada");
    ASSERT_TRUE(
        gameplay_api::move_item(server.app.world(), PlayerId{.value = 0}, kept, chest, 0, 0, false).has_value());
    server.tick(150);
    const auto back = gameplay_api::placed_item(server.app.world(), sword);
    if (!back) {
        FAIL() << "the sword is in the world again";
    }
    EXPECT_EQ(back->place.container, chest);
    EXPECT_EQ(back->place.x, 0U);
    EXPECT_EQ(back->place.y, 3U) << "below the kept sword (3 tall)";
    EXPECT_EQ(server.chest("Ada").size(), 2U) << "saved";
}

TEST(Market, TwoBuyersOnTwoServersOneGetsIt) {
    const engine_store::SharedMemoryRecordBackend shared;
    Server first(RecordStore(shared.share()));
    Server second(RecordStore(shared.share()));
    first.start(0, "Ada", 3);
    const ItemUid sword = first.give_sword(0, "Ada");
    first.send(0, "market.open");
    first.send(0, "market.list " + std::to_string(sword.value) + " 30");
    const auto bob = first.start(1, "Bob", 100);
    const auto cid = second.start(1, "Cid", 100);
    first.send(1, "market.open");
    second.send(1, "market.open");
    const ItemUid bob_copy = first.window("Bob").at(0).uid;
    const ItemUid cid_copy = second.window("Cid").at(0).uid;
    first.drag_into_bag(1, "Bob", bob_copy);
    second.drag_into_bag(1, "Cid", cid_copy);
    EXPECT_EQ(first.notice(bob), "");
    EXPECT_EQ(second.notice(cid), "someone else bought that");
    EXPECT_EQ(second.bag("Cid"), (Stacks{{"gold", 100}}));
    EXPECT_EQ(first.balance("Ada"), 30U);
}

// A handle on shared records that runs `before_listing_delete` once, just before it commits a batch that removes a
// listing: what another server does between this server's reads and its write.
class RacingBackend final : public engine_store::RecordBackend {
public:
    RacingBackend(std::unique_ptr<engine_store::RecordBackend> records, std::function<void()>* before_listing_delete)
        : records_(std::move(records)), before_listing_delete_(before_listing_delete) {}

    [[nodiscard]] std::expected<std::optional<std::string>, std::string> read(const RecordKey& key) const override {
        return records_->read(key);
    }
    [[nodiscard]] std::expected<std::vector<std::string>, std::string> parts(std::string_view owner) const override {
        return records_->parts(owner);
    }
    [[nodiscard]] std::expected<void, engine_store::RecordCommitError> commit(
        std::span<const engine_store::RecordExpectation> expected,
        std::span<const engine_store::RecordChange> changes) override {
        const bool deletes_a_listing = std::ranges::any_of(changes, [](const engine_store::RecordChange& change) {
            return change.kind == engine_store::RecordChange::Kind::Delete && change.key.owner == "market/dev";
        });
        if (deletes_a_listing && *before_listing_delete_) {
            std::exchange(*before_listing_delete_, {})();
        }
        return records_->commit(expected, changes);
    }
    [[nodiscard]] std::string location() const override {
        return records_->location();
    }

private:
    std::unique_ptr<engine_store::RecordBackend> records_;
    std::function<void()>* before_listing_delete_;  // owned by the test
};

TEST(Market, ABuyerWhoseListingWasBoughtBetweenItsReadAndItsWritePaysNothing) {
    const engine_store::SharedMemoryRecordBackend shared;
    std::function<void()> race;
    Server first(RecordStore(std::make_unique<RacingBackend>(shared.share(), &race)));
    Server second(RecordStore(shared.share()));
    first.start(0, "Ada", 3);
    const ItemUid sword = first.give_sword(0, "Ada");
    first.send(0, "market.open");
    first.send(0, "market.list " + std::to_string(sword.value) + " 30");
    const auto bob = first.start(1, "Bob", 100);
    const auto cid = second.start(1, "Cid", 100);
    first.send(1, "market.open");
    second.send(1, "market.open");
    const ItemUid bob_copy = first.window("Bob").at(0).uid;
    const ItemUid cid_copy = second.window("Cid").at(0).uid;
    bool raced = false;
    race = [&] {
        raced = true;
        second.drag_into_bag(1, "Cid", cid_copy);
    };
    first.drag_into_bag(1, "Bob", bob_copy);
    ASSERT_TRUE(raced) << "Cid bought while Bob's write was pending";
    EXPECT_EQ(second.notice(cid), "");
    EXPECT_EQ(second.bag("Cid"), (Stacks{{"gold", 70}, {"short_sword", 1}}));
    EXPECT_NE(first.notice(bob), "") << "Bob's write was refused";
    EXPECT_EQ(first.bag("Bob"), (Stacks{{"gold", 100}}));
    EXPECT_EQ(first.balance("Ada"), 30U) << "the seller was paid once";
}

TEST(Market, ListingsAndTheMarketClockSurviveARestart) {
    const engine_store::SharedMemoryRecordBackend shared;
    {
        Server before(RecordStore(shared.share()));
        before.start(0, "Ada", 3);
        const ItemUid sword = before.give_sword(0, "Ada");
        before.send(0, "market.open");
        before.send(0, "market.list " + std::to_string(sword.value) + " 30");
        before.tick(64);
        const auto saved = before.record("market/dev", std::string(clock_part));
        if (!saved) {
            FAIL();
        }
        EXPECT_GE(saved->at("seconds").get<std::uint64_t>(), 1U);
    }
    Server after(RecordStore(shared.share()));
    after.tick();
    EXPECT_GE(after.app.world().resource<MarketClock>().seconds, 1.0) << "the clock went on";
    after.start(1, "Bob", 100);
    after.send(1, "market.open");
    EXPECT_EQ(after.window("Bob").size(), 1U) << "the listing is still offered";
}

// Ada lists a sword; Bob (player 1, this machine's player) is at the market.
struct ListedForBob {
    Server server;
    ItemUid sword;
    ItemUid copy;

    static MarketConfig config(std::optional<gameplay_api::SoundCue> sound) {
        MarketConfig made = test_config();
        made.purchase_sound = std::move(sound);
        return made;
    }
    explicit ListedForBob(std::optional<gameplay_api::SoundCue> sound)
        : server(RecordStore::in_memory(), config(std::move(sound))) {
        server.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
        server.start(0, "Ada", 20);
        sword = server.give_sword(0, "Ada");
        server.send(0, "market.list " + std::to_string(sword.value) + " 50");
        server.start(1, "Bob", 200);
        server.send(1, "market.open");
        server.tick();
        copy = server.window("Bob").at(0).uid;
    }
};

TEST(Market, APurchaseIsHeardOnceByTheBuyer) {
    ListedForBob game(gameplay_api::SoundCue{.path = "sounds/purchase.wav", .volume = 0.5F});
    EXPECT_TRUE(game.server.heard().empty());
    game.server.drag_into_bag(1, "Bob", game.copy);
    game.server.tick();
    EXPECT_EQ(game.server.heard(), std::vector<std::string>{"purchase/" + std::to_string(game.sword.value)});
    game.server.tick(20);
    EXPECT_TRUE(game.server.heard().empty()) << "a purchase is heard once";
}

TEST(Market, TakingAnOwnListingBackIsNoPurchase) {
    MarketConfig config;
    config.purchase_sound = gameplay_api::SoundCue{.path = "sounds/purchase.wav", .volume = 0.5F};
    Server server(RecordStore::in_memory(), config);
    server.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    server.start(0, "Ada", 20);
    const ItemUid sword = server.give_sword(0, "Ada");
    server.send(0, "market.open");
    server.send(0, "market.list " + std::to_string(sword.value) + " 50");
    server.tick();
    server.drag_into_bag(0, "Ada", server.window("Ada").at(0).uid);
    server.tick();
    EXPECT_EQ(server.bag("Ada"), (Stacks{{"gold", 17}, {"short_sword", 1}}));
    EXPECT_TRUE(server.heard().empty());
}

TEST(Market, APurchaseIsSilentByDefault) {
    ListedForBob game(std::nullopt);
    game.server.drag_into_bag(1, "Bob", game.copy);
    game.server.tick();
    EXPECT_EQ(game.server.bag("Bob"), (Stacks{{"gold", 150}, {"short_sword", 1}}));
    EXPECT_TRUE(game.server.heard().empty());
}

TEST(Market, ATooLoudPurchaseNamesItsField) {
    engine_api::App app;
    MarketConfig config;
    config.purchase_sound = gameplay_api::SoundCue{.path = "sounds/purchase.wav", .volume = 99.0F};
    app.world().insert_resource(config);
    try {
        install_market(app);
        FAIL() << "the volume must be refused";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid MarketConfig: purchase_sound"), std::string::npos)
            << error.what();
    }
}

}  // namespace
}  // namespace retreat::modules_market
