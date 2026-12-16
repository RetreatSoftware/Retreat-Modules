// Direct trade: the trade rules (pure) and the module on a server: requests in the city only and near each other,
// offers as ordinary item moves, the partner's private copies, a change taking confirmations back, the swap in one
// saved write (gold included), a swap that does not fit, and cancelling or leaving returning the offer. Hand-made bags
// stand in for the bag module. Replaces these Rust tests of tests/direct_trade/main.rs:
//   an_accepted_request_opens_a_trade_and_both_must_confirm
//   a_changed_offer_takes_both_confirmations_back
//   requests_refuse_oneself_and_busy_traders_and_expire
//   both_confirm_and_everything_changes_hands_in_one_saved_write
//   changing_an_offer_takes_both_confirmations_back
//   a_swap_that_does_not_fit_moves_nothing
//   trading_is_only_in_the_city_and_leaving_it_ends_the_trade
//   traders_must_stand_near_each_other_and_walking_apart_ends_the_trade
//   offering_needs_a_trade
//   the_hud_line_says_who_confirmed
//   a_confirmation_for_an_offer_that_changed_on_the_way_is_refused
//   an_offer_that_does_not_fit_back_into_the_bag_goes_to_the_town_chest
//   a_finished_trade_is_heard_once_by_the_player_here
//   a_finished_trade_is_silent_by_default
//   a_too_loud_trade_names_its_field
//   a_trade_after_a_logout_and_login_is_heard_again
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_direct_trade/module.hpp"

namespace retreat::modules_direct_trade {
namespace {

using gameplay_api::CharacterId;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;
using Stacks = std::vector<std::pair<std::string, std::uint32_t>>;

CharacterId id(const char* name) {
    return CharacterId{.value = name};
}

// ---- Pure rules ----

TEST(TradeRules, AnAcceptedRequestOpensATradeAndBothMustConfirm) {
    TradeBook book;
    ASSERT_TRUE(book.request(id("ada-1"), id("bob-1"), 100).has_value());
    ASSERT_NE(book.request_for(id("bob-1")), nullptr);
    EXPECT_EQ(book.request_for(id("bob-1"))->from, id("ada-1"));
    ASSERT_TRUE(book.accept(id("bob-1")).has_value());
    ASSERT_NE(book.trade_of(id("ada-1")), nullptr);
    EXPECT_EQ(book.trade_of(id("ada-1"))->partner_of(id("bob-1")), id("ada-1"));
    ASSERT_TRUE(book.confirm(id("ada-1")).has_value());
    EXPECT_FALSE(book.trade_of(id("ada-1"))->both_confirmed());
    ASSERT_TRUE(book.confirm(id("bob-1")).has_value());
    EXPECT_TRUE(book.trade_of(id("ada-1"))->both_confirmed());
}

TEST(TradeRules, AChangedOfferTakesBothConfirmationsBack) {
    TradeBook book;
    ASSERT_TRUE(book.request(id("ada-1"), id("bob-1"), 100).has_value());
    ASSERT_TRUE(book.accept(id("bob-1")).has_value());
    book.see_offers(id("ada-1"), {{1, 1}}, {});
    ASSERT_TRUE(book.confirm(id("ada-1")).has_value());
    ASSERT_TRUE(book.confirm(id("bob-1")).has_value());
    book.see_offers(id("bob-1"), {}, {{1, 1}});
    EXPECT_TRUE(book.trade_of(id("ada-1"))->both_confirmed()) << "nothing changed";
    book.see_offers(id("bob-1"), {{2, 50}}, {{1, 1}});
    const Trade* trade = book.trade_of(id("ada-1"));
    EXPECT_FALSE(trade->a_confirmed || trade->b_confirmed);
}

TEST(TradeRules, RequestsRefuseOneselfAndBusyTradersAndExpire) {
    TradeBook book;
    EXPECT_EQ(book.request(id("ada-1"), id("ada-1"), 10).error(), "you cannot trade with yourself");
    ASSERT_TRUE(book.request(id("ada-1"), id("bob-1"), 10).has_value());
    ASSERT_TRUE(book.accept(id("bob-1")).has_value());
    EXPECT_EQ(book.request(id("cid-1"), id("ada-1"), 10).error(), "they are already trading");
    ASSERT_TRUE(book.request(id("cid-1"), id("dee-1"), 1).has_value());
    book.tick();
    EXPECT_EQ(book.accept(id("dee-1")).error(), "nobody asked you to trade");
    const std::vector<CharacterId> allowed{id("ada-1")};
    EXPECT_EQ(book.keep_only(allowed), (std::vector<CharacterId>{id("ada-1"), id("bob-1")}));
    EXPECT_TRUE(book.trades.empty());
}

TEST(TradeRules, TheHudLineSaysWhoConfirmed) {
    TradeState state;
    state.partner = "Bob";
    state.you_confirmed = true;
    EXPECT_EQ(trade_line(state), "Trading with Bob: you confirmed, Bob has not confirmed");
}

// ---- The module ----

gameplay_api::ItemBase base_of(const char* name, std::uint32_t w, std::uint32_t h, std::uint32_t max_stack) {
    gameplay_api::ItemBase base;
    base.id = name;
    base.name = name;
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
ContainerId offer_of(const std::string& name) {
    return gameplay_api::container_id(ContainerKind::TradeOffer, character(name).id);
}
ContainerId view_of(const std::string& name) {
    return gameplay_api::container_id(ContainerKind::TradeView, character(name).id);
}

class Game {
public:
    Game() {
        engine_api::World& world = app.world();
        world.insert_resource(engine_store::RecordStore::in_memory());
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        gameplay_api::GridItemCatalog catalog;
        catalog.bases = {base_of("greatsword", 1, 4, 1), base_of("cap", 2, 2, 1), base_of("gold", 1, 1, 1000)};
        catalog.rarities = {gameplay_api::ItemRarity{
            .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
        world.insert_resource(std::move(catalog));
        install_direct_trade(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value()) << (finished ? "" : finished.error().message);
        // A city (safe) around the origin and a dungeon to the east.
        const auto area = [](const char* name, gameplay_api::Vec2 min, gameplay_api::Vec2 max, bool safe) {
            return gameplay_api::Area{.id = {.value = name},
                                      .name = name,
                                      .rules = {.safe = safe, .pvp = !safe, .tier = 0, .max_entry_level = {}},
                                      .min = min,
                                      .max = max,
                                      .home = safe};
        };
        world.resource<gameplay_api::MapAreas>().areas = {area("city", {-40.0F, -40.0F}, {40.0F, 40.0F}, true),
                                                          area("dungeon", {400.0F, -40.0F}, {600.0F, 40.0F}, false)};
    }

    // `name` playing as `player` in the city with a hand-made `columns` x 4 bag.
    engine_api::Entity start(std::uint32_t player, const std::string& name, std::uint32_t columns) {
        engine_api::World& world = app.world();
        const gameplay_api::PlayingCharacter playing = character(name);
        const engine_api::Entity body = spawn_body(player, name, static_cast<float>(player));
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = bag_of(name),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(columns, 4, 0),
                                        .character = playing.id,
                                        .only_in_safe_area = false,
                                        .drop_command = "bag.put",
                                        .record_owner = gameplay_api::character_record_owner(playing.id),
                                        .record_part = "bag"},
            PlayerId{.value = player}, std::nullopt);
        tick();
        return body;
    }
    engine_api::Entity spawn_body(std::uint32_t player, const std::string& name, float x) {
        engine_api::World& world = app.world();
        const gameplay_api::PlayingCharacter playing = character(name);
        const auto body = world.spawn_named("character_" + playing.id.value + "_1");
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = player});
        world.add<gameplay_api::PlayingCharacter>(*body, playing);
        move(*body, x);
        world.add<gameplay_api::InArea>(*body, gameplay_api::InArea{.area = {.value = "city"}});
        return *body;
    }
    void move(engine_api::Entity body, float x) {
        app.world().add<engine_api::Transform>(body, engine_api::Transform{.translation = {x, 0.6F, 0.0F}});
    }

    ItemUid add(std::uint32_t player, const std::string& name, gameplay_api::NewItems items) {
        const auto added =
            gameplay_api::add_to_container(app.world(), PlayerId{.value = player}, bag_of(name), std::move(items), {});
        EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        return added && !added->empty() ? added->front() : ItemUid{};
    }
    ItemUid give(std::uint32_t player, const std::string& name, const char* base, std::uint32_t w, std::uint32_t h) {
        return add(player, name,
                   gameplay_api::NewItems{.unique = {gameplay_api::GridItem{.uid = {},
                                                                            .base = base,
                                                                            .rarity = "common",
                                                                            .affixes = {},
                                                                            .level_requirement = 1,
                                                                            .quantity = 1,
                                                                            .size = {w, h}}},
                                          .stack = std::nullopt});
    }
    ItemUid give_gold(std::uint32_t player, const std::string& name, std::uint32_t amount) {
        return add(player, name,
                   gameplay_api::NewItems{.unique = {},
                                          .stack = gameplay_api::StackAmount{.base = "gold", .quantity = amount}});
    }

    void tick(int times = 1) {
        for (int i = 0; i < times; ++i) {
            app.run_fixed_tick();
            for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
                app.world().despawn(entity);
            }
        }
    }
    void send(std::uint32_t player, const std::string& line) {
        app.world().insert_resource(engine_api::NetCommandSender{player});
        const auto result = engine_api::run_command_line(app.world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
        app.world().insert_resource(engine_api::NetCommandSender{});
        tick();
    }
    void put(std::uint32_t player, ItemUid item, std::uint32_t x = 0) {
        send(player, "trade.put " + std::to_string(item.value) + " " + std::to_string(x) + " 0 0");
    }

    TradeState state(const std::string& name) {
        const auto entity = gameplay_api::named_entity(app.world(), trade_state_name(character(name).id));
        EXPECT_TRUE(entity.has_value()) << name;
        return entity ? app.world().get<TradeState>(*entity) : TradeState{};
    }
    Stacks bases(const ContainerId& container) {
        Stacks found;
        for (const auto& placed : gameplay_api::container_items(app.world(), container)) {
            found.emplace_back(placed.item.base, placed.item.quantity);
        }
        std::ranges::sort(found);
        return found;
    }
    std::uint32_t private_to(ItemUid item) {
        const auto entity = gameplay_api::named_entity(app.world(), gameplay_api::item_entity_name(item));
        EXPECT_TRUE(entity.has_value());
        return entity ? app.world().get<engine_api::NetPrivateTo>(*entity).client_id : 999;
    }
    std::optional<engine_store::Json> record(const engine_store::RecordKey& key) {
        const auto read = app.world().resource<engine_store::RecordStore>().read(key);
        EXPECT_TRUE(read.has_value());
        return read && *read ? std::optional((*read)->data) : std::nullopt;
    }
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

// Ada and Bob trading: Ada offers a greatsword, Bob 150 gold.
struct Trading {
    Game game;
    ItemUid sword;
    ItemUid gold;

    Trading() {
        game.start(0, "Ada", 4);
        game.start(1, "Bob", 4);
        sword = game.give(0, "Ada", "greatsword", 1, 4);
        gold = game.give_gold(1, "Bob", 150);
        game.send(0, "trade.request bob");
        EXPECT_EQ(game.state("Bob").requested_by, "Ada");
        game.send(1, "trade.accept");
        EXPECT_EQ(game.state("Ada").partner, "Bob");
        EXPECT_EQ(game.state("Bob").partner, "Ada");
        game.put(0, sword);
        game.put(1, gold);
    }
};

TEST(DirectTrade, BothConfirmAndEverythingChangesHandsInOneSavedWrite) {
    Trading trading;
    Game& game = trading.game;
    EXPECT_EQ(game.bases(offer_of("Ada")), (Stacks{{"greatsword", 1}}));
    // Bob sees a copy of Ada's offer, sent only to him.
    EXPECT_EQ(game.bases(view_of("Bob")), (Stacks{{"greatsword", 1}}));
    const auto copies = gameplay_api::container_items(game.app.world(), view_of("Bob"));
    ASSERT_EQ(copies.size(), 1U);
    EXPECT_GE(copies[0].item.uid.value, gameplay_api::display_uid_base);
    EXPECT_EQ(game.private_to(copies[0].item.uid), 1U);
    game.send(0, "trade.confirm");
    EXPECT_TRUE(game.state("Bob").they_confirmed);
    game.send(1, "trade.confirm");
    EXPECT_EQ(game.state("Ada").partner, "") << "the trade is over";
    EXPECT_EQ(game.bases(bag_of("Ada")), (Stacks{{"gold", 150}}));
    EXPECT_EQ(game.bases(bag_of("Bob")), (Stacks{{"greatsword", 1}}));
    EXPECT_TRUE(game.bases(offer_of("Ada")).empty());
    EXPECT_TRUE(game.bases(view_of("Bob")).empty());
    // The same items (uids), now private to their new owners, and saved so.
    const auto moved_sword = gameplay_api::placed_item(game.app.world(), trading.sword);
    if (!moved_sword) {
        FAIL();
    }
    EXPECT_EQ(moved_sword->place.container, bag_of("Bob"));
    EXPECT_EQ(game.private_to(trading.sword), 1U);
    const auto moved_gold = gameplay_api::placed_item(game.app.world(), trading.gold);
    if (!moved_gold) {
        FAIL();
    }
    EXPECT_EQ(moved_gold->place.container, bag_of("Ada"));
    const auto saved = [&](const char* owner, std::string_view part) {
        const auto data = game.record({.owner = owner, .part = std::string(part)});
        return data ? data->at("items").size() : std::size_t{999};
    };
    EXPECT_EQ(saved("character/ada-1", "bag"), 1U);
    EXPECT_EQ(saved("character/bob-1", "bag"), 1U);
    EXPECT_EQ(saved("character/ada-1", trade_record_part), 0U);
    EXPECT_EQ(saved("character/bob-1", trade_record_part), 0U);
}

TEST(DirectTrade, ChangingAnOfferTakesBothConfirmationsBack) {
    {
        Trading trading;
        Game& game = trading.game;
        game.send(0, "trade.confirm");
        game.send(1, "trade.cancel");
        EXPECT_EQ(game.state("Ada").notice, "Bob cancelled the trade");
        // The offers went back into the bags.
        EXPECT_EQ(game.bases(bag_of("Ada")), (Stacks{{"greatsword", 1}}));
        EXPECT_EQ(game.bases(bag_of("Bob")), (Stacks{{"gold", 150}}));
    }
    Trading trading;
    Game& game = trading.game;
    game.send(0, "trade.confirm");
    const ItemUid cap = game.give(0, "Ada", "cap", 2, 2);
    game.put(0, cap, 2);
    EXPECT_FALSE(game.state("Ada").you_confirmed) << "her change took it back";
    game.send(1, "trade.confirm");
    EXPECT_TRUE(game.state("Ada").they_confirmed);
    EXPECT_TRUE(game.bases(bag_of("Bob")).empty()) << "no swap with one confirmation";
}

TEST(DirectTrade, ASwapThatDoesNotFitMovesNothing) {
    Game game;
    game.start(0, "Ada", 4);
    game.start(1, "Bob", 1);
    const ItemUid sword = game.give(0, "Ada", "greatsword", 1, 4);
    game.give(1, "Bob", "greatsword", 1, 4);
    game.send(0, "trade.request Bob");
    game.send(1, "trade.accept");
    game.put(0, sword);
    game.send(0, "trade.confirm");
    game.send(1, "trade.confirm");
    EXPECT_EQ(game.state("Ada").notice, "Bob's bag has no room for Ada's offer");
    EXPECT_EQ(game.bases(offer_of("Ada")), (Stacks{{"greatsword", 1}}));
    EXPECT_FALSE(game.state("Ada").you_confirmed);
    EXPECT_EQ(game.state("Ada").partner, "Bob") << "still trading";
}

TEST(DirectTrade, TradingIsOnlyInTheCityAndLeavingItEndsTheTrade) {
    Trading trading;
    Game& game = trading.game;
    const auto ada = gameplay_api::named_entity(game.app.world(), "character_ada-1_1");
    ASSERT_TRUE(ada.has_value());
    game.app.world().add<gameplay_api::InArea>(*ada, gameplay_api::InArea{.area = {.value = "dungeon"}});
    game.tick();
    EXPECT_EQ(game.state("Bob").partner, "");
    EXPECT_EQ(game.state("Bob").notice, "the trade ended");
    // Ada is outside the city: her offer cannot move there; Bob's came back.
    EXPECT_EQ(game.bases(bag_of("Bob")), (Stacks{{"gold", 150}}));
    game.send(0, "trade.request Bob");
    EXPECT_EQ(game.state("Ada").notice, "trade in the city");
    game.send(1, "trade.request Ada");
    EXPECT_EQ(game.state("Bob").notice, "Ada is not in the city");
}

TEST(DirectTrade, TradersMustStandNearEachOtherAndWalkingApartEndsTheTrade) {
    Game game;
    const auto ada = game.start(0, "Ada", 4);
    game.start(1, "Bob", 4);
    game.move(ada, -6.0F);
    game.send(0, "trade.request Bob");
    EXPECT_EQ(game.state("Ada").notice, "walk up to Bob to trade");
    game.move(ada, -3.0F);
    game.send(0, "trade.request Bob");
    EXPECT_EQ(game.state("Bob").requested_by, "Ada");
    // Ada steps away before Bob accepts: refused.
    game.move(ada, -8.0F);
    game.send(1, "trade.accept");
    EXPECT_EQ(game.state("Bob").notice, "walk up to them to trade");
    game.move(ada, -3.0F);
    game.send(0, "trade.request Bob");
    game.send(1, "trade.accept");
    EXPECT_EQ(game.state("Ada").partner, "Bob");
    game.move(ada, -10.0F);
    game.tick();
    EXPECT_EQ(game.state("Ada").partner, "");
    EXPECT_EQ(game.state("Bob").notice, "the trade ended: too far apart");
}

TEST(DirectTrade, OfferingNeedsATrade) {
    Game game;
    game.start(0, "Ada", 4);
    const ItemUid sword = game.give(0, "Ada", "greatsword", 1, 4);
    game.put(0, sword);
    EXPECT_EQ(game.state("Ada").notice, "start a trade first");
    EXPECT_EQ(game.bases(bag_of("Ada")), (Stacks{{"greatsword", 1}}));
}

TEST(DirectTrade, AConfirmationForAnOfferThatChangedOnTheWayIsRefused) {
    const auto lines = [](std::uint32_t quantity) { return std::vector<OfferLine>{OfferLine{"gold", quantity, 0, 0}}; };
    const std::uint64_t seen = offer_signature(lines(150));
    EXPECT_EQ(seen, offer_signature(lines(150))) << "the same offer, the same signature";
    EXPECT_NE(seen, offer_signature(lines(100)));
    {
        Trading trading;
        // Ada confirms what she saw of Bob's offer: 150 gold at (0, 0).
        trading.game.send(0, "trade.confirm " + std::to_string(seen));
        EXPECT_TRUE(trading.game.state("Ada").you_confirmed);
    }
    Trading trading;
    trading.game.send(0, "trade.confirm " + std::to_string(offer_signature(lines(100))));
    EXPECT_FALSE(trading.game.state("Ada").you_confirmed);
    EXPECT_EQ(trading.game.state("Ada").notice, "the offer changed; look again before confirming");
}

TEST(DirectTrade, AnOfferThatDoesNotFitBackIntoTheBagGoesToTheTownChest) {
    Trading trading;
    Game& game = trading.game;
    // Ada's bag fills up while the sword is offered, then the trade ends.
    for (int i = 0; i < 4; ++i) {
        game.give(0, "Ada", "greatsword", 1, 4);
    }
    game.send(0, "trade.cancel");
    EXPECT_TRUE(game.bases(offer_of("Ada")).empty());
    EXPECT_FALSE(gameplay_api::placed_item(game.app.world(), trading.sword).has_value()) << "it left the world here";
    const auto chest = game.record(gameplay_api::town_chest_key(character("Ada").account));
    if (!chest) {
        FAIL() << "the account's chest record";
    }
    EXPECT_EQ(chest->at("items")[0].at("uid").get<std::uint64_t>(), trading.sword.value);
    const auto offer = game.record({.owner = "character/ada-1", .part = std::string(trade_record_part)});
    if (!offer) {
        FAIL();
    }
    EXPECT_TRUE(offer->at("items").empty()) << "the offer was saved empty in the same write";
}

// Crawler phase 6: Bob (player 1) plays on this machine.
void listen_as_bob(Game& game, bool with_sound) {
    if (with_sound) {
        game.app.world().resource<DirectTradeConfig>().done_sound =
            gameplay_api::SoundCue{.path = "sounds/trade_done.wav", .volume = 0.5F};
    }
    game.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
    game.tick();
}

TEST(DirectTrade, AFinishedTradeIsHeardOnceByThePlayerHere) {
    Trading trading;
    Game& game = trading.game;
    listen_as_bob(game, true);
    game.send(0, "trade.confirm");
    EXPECT_TRUE(game.heard().empty()) << "not before both confirmed";
    game.send(1, "trade.confirm");
    EXPECT_EQ(game.heard(), std::vector<std::string>{"trade/bob-1/1"});
    EXPECT_EQ(game.state("Ada").trades_done, 1U);
    game.tick(10);
    EXPECT_TRUE(game.heard().empty()) << "a trade is heard once";
}

TEST(DirectTrade, AFinishedTradeIsSilentByDefault) {
    Trading trading;
    Game& game = trading.game;
    listen_as_bob(game, false);
    game.send(0, "trade.confirm");
    game.send(1, "trade.confirm");
    EXPECT_EQ(game.state("Bob").trades_done, 1U);
    EXPECT_TRUE(game.heard().empty());
}

TEST(DirectTrade, ATradeAfterALogoutAndLoginIsHeardAgain) {
    Trading trading;
    Game& game = trading.game;
    listen_as_bob(game, true);
    game.send(0, "trade.confirm");
    game.send(1, "trade.confirm");
    EXPECT_EQ(game.heard(), std::vector<std::string>{"trade/bob-1/1"});
    // Bob logs out and in again.
    const auto body = gameplay_api::named_entity(game.app.world(), "character_bob-1_1");
    ASSERT_TRUE(body.has_value());
    game.app.world().despawn(*body);
    game.tick(2);
    game.spawn_body(1, "Bob", 1.0F);
    game.tick(2);
    EXPECT_EQ(game.state("Bob").trades_done, 0U) << "a new session";
    const ItemUid gold = game.give_gold(1, "Bob", 10);
    game.send(0, "trade.request bob");
    game.send(1, "trade.accept");
    game.put(1, gold);
    game.send(0, "trade.confirm");
    game.send(1, "trade.confirm");
    EXPECT_EQ(game.state("Bob").trades_done, 1U);
    EXPECT_EQ(game.heard(), std::vector<std::string>{"trade/bob-1/1"});
}

TEST(DirectTrade, ATooLoudTradeNamesItsField) {
    engine_api::App app;
    DirectTradeConfig config;
    config.done_sound = gameplay_api::SoundCue{.path = "sounds/trade_done.wav", .volume = 99.0F};
    app.world().insert_resource(config);
    try {
        install_direct_trade(app);
        FAIL() << "the volume must be refused";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid DirectTradeConfig: done_sound"), std::string::npos)
            << error.what();
    }
}

}  // namespace
}  // namespace retreat::modules_direct_trade
