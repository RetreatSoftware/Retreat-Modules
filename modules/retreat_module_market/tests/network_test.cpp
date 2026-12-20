// The market over the network (new in C++; the Rust build checked it in the crawler testbed): clients list, buy and
// take back through the market window while the link has latency, jitter and loss. Gold and items are never lost, made
// or copied: a listing, a purchase or a take-back happens once or not at all, also when two buyers want one listing,
// when seller and buyer act in the same tick, when a listing ends under a buyer and when a player disconnects right
// after asking. A real server and real clients joined by the engine's in-process network (NetHarness); the bag's drop
// command is the contract's `put_request` (grid_inventory is not linked: modules never depend on each other).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_module_market/module.hpp"

namespace retreat::modules_market {
namespace {

using engine_store::Json;
using engine_store::RecordKey;
using gameplay_api::ContainerKind;
using gameplay_api::PlacedItem;

constexpr std::array<const char*, 3> names{"Ada", "Bob", "Cid"};

std::string lower(std::size_t who) {
    std::string name = names.at(who);
    name[0] = static_cast<char>(name[0] - 'A' + 'a');
    return name;
}
gameplay_api::CharacterId character_id(std::size_t who) {
    return gameplay_api::CharacterId{.value = lower(who) + "-1"};
}
gameplay_api::AccountId account_id(std::size_t who) {
    return gameplay_api::AccountId{.value = lower(who)};
}
gameplay_api::ContainerId bag_id(std::size_t who) {
    return gameplay_api::container_id(ContainerKind::Bag, character_id(who));
}
gameplay_api::ContainerId window_id(std::size_t who) {
    return gameplay_api::container_id(ContainerKind::Market, character_id(who));
}

engine_api::CommandResult bag_put(engine_api::World& world, const engine_api::CommandArgs& args) {
    return gameplay_api::put_request(world, args, "bag.put", ContainerKind::Bag);
}

gameplay_api::ItemBase base_of(const char* id, std::uint32_t w, std::uint32_t h, std::uint32_t max_stack) {
    gameplay_api::ItemBase base;
    base.id = id;
    base.name = id;
    base.size = gameplay_api::UVec2{w, h};
    base.max_stack = max_stack;
    base.color = {0.5F, 0.5F, 0.5F};
    return base;
}

void market_game(engine_api::App& app, float listing_seconds) {
    engine_api::World& world = app.world();
    world.insert_resource(engine_store::RecordStore::in_memory());
    world.insert_resource(engine_api::SimulationRng::from_seed(1));
    gameplay_api::GridItemCatalog catalog;
    catalog.bases = {base_of("short_sword", 1, 3, 1), base_of("gold", 1, 1, 1000)};
    catalog.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    world.insert_resource(std::move(catalog));
    MarketConfig config;
    config.fee_percent = 10;
    config.listing_seconds = listing_seconds;
    config.clock_save_seconds = 0.5F;
    config.refresh_seconds = 0.03F;
    world.insert_resource(std::move(config));
    install_market(app);
    engine_api::register_command(app, "bag.put", "bag.put <uid> <x> <y> <0|1>", &bag_put);
    engine_api::allow_client_command(app, "bag.put");
    world.insert_resource(gameplay_api::GameWorld{.id = "dev"});
    world.resource<gameplay_api::ServiceSpots>().spots = {
        gameplay_api::ServiceSpot{.kind = std::string(market_spot_kind), .position = {}, .radius = 3.0F}};
}
void long_listings(engine_api::App& app) {
    market_game(app, 600.0F);
}
void short_listings(engine_api::App& app) {
    market_game(app, 1.0F);
}

engine_netcore::HarnessConfig harness_config(float loss, std::uint64_t seed) {
    engine_netcore::HarnessConfig made;
    // A short link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate seconds.
    made.margin_ticks = 2;
    made.seed = seed;
    made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
    made.down = made.up;
    made.allowed_commands = {"market.open", "market.close", "market.list", "bag.put"};
    return made;
}

struct Session;
// Runs the session on until nothing about the sword, the gold and the windows changes any more (see below).
void settle(Session& session, std::uint64_t at_least = 6);

// Ada, Bob and Cid at the market, Ada with a sword and 20 gold, Bob and Cid with 200 gold each.
struct Session {
    std::size_t players = 2;  // Ada and Bob; Cid only where a test needs a second buyer (every machine costs ticks)
    engine_netcore::NetHarness harness;
    std::uint64_t sword = 0;

    Session(float loss, std::uint64_t seed = 11, engine_netcore::HarnessGame game = &long_listings,
            std::size_t player_count = 2)
        : players(player_count), harness(harness_config(loss, seed), static_cast<std::uint32_t>(player_count), game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        engine_api::World& world = server().world();
        for (std::size_t who = 0; who < players; ++who) {
            const gameplay_api::PlayerId player{.value = harness.client(who).id()};
            const auto body = world.spawn_named("character_" + character_id(who).value + "_1");
            EXPECT_TRUE(body.has_value());
            world.add<gameplay_api::PlayerId>(*body, player);
            world.add<gameplay_api::PlayingCharacter>(
                *body, gameplay_api::PlayingCharacter{
                           .id = character_id(who), .name = names.at(who), .account = account_id(who)});
            world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {0.0F, 0.9F, 0.0F}});
        }
        harness.run(4);
        for (std::size_t who = 0; who < players; ++who) {
            const gameplay_api::PlayerId player{.value = harness.client(who).id()};
            gameplay_api::spawn_container(
                world,
                gameplay_api::ItemContainer{.id = bag_id(who),
                                            .kind = ContainerKind::Bag,
                                            .title = "Bag",
                                            .layout = gameplay_api::ContainerLayout::grid(6, 6, 0),
                                            .character = character_id(who),
                                            .only_in_safe_area = false,
                                            .drop_command = "bag.put",
                                            .record_owner = gameplay_api::character_record_owner(character_id(who)),
                                            .record_part = "bag"},
                player, std::nullopt);
            gameplay_api::NewItems items{
                .unique = {}, .stack = gameplay_api::StackAmount{.base = "gold", .quantity = who == 0 ? 20U : 200U}};
            const auto added = gameplay_api::add_to_container(world, player, bag_id(who), std::move(items), {});
            EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
            if (who == 0) {
                const auto made = gameplay_api::add_to_container(
                    world, player, bag_id(who),
                    gameplay_api::NewItems{.unique = {gameplay_api::GridItem{.uid = {},
                                                                             .base = "short_sword",
                                                                             .rarity = "common",
                                                                             .affixes = {},
                                                                             .level_requirement = 1,
                                                                             .quantity = 1,
                                                                             .size = {1, 3}}},
                                           .stack = std::nullopt},
                    {});
                EXPECT_TRUE(made.has_value());
                sword = made ? made->front().value : 0;
            }
        }
        // Until every client sees its bag as the server has it, at most 120 ticks.
        for (int waited = 0; waited < 120 && !bags_agree(); ++waited) {
            harness.run(1);
        }
    }

    // Ada's 20 gold and 200 for every other player.
    [[nodiscard]] std::uint64_t start_gold() const {
        return 20 + 200 * (players - 1);
    }

    [[nodiscard]] bool bags_agree() {
        for (std::size_t who = 0; who < players; ++who) {
            const auto seen =
                gameplay_api::container_record(gameplay_api::container_items(client(who).world(), bag_id(who)));
            const auto held =
                gameplay_api::container_record(gameplay_api::container_items(server().world(), bag_id(who)));
            if (seen.dump() != held.dump() || gameplay_api::container_items(server().world(), bag_id(who)).empty()) {
                return false;
            }
        }
        return true;
    }

    engine_api::App& server() {
        return harness.server_app();
    }
    engine_api::App& client(std::size_t who) {
        return harness.client_app(who);
    }
    void queue(std::size_t who, const std::string& line) {
        harness.client(who).queue_input(line);
    }
    void disconnect(std::size_t who) {
        harness.client(who).close(client(who).world());
    }

    // The first market copy client `who` sees (0: none).
    std::uint64_t copy_seen(std::size_t who) {
        const auto items = gameplay_api::container_items(client(who).world(), window_id(who));
        return items.empty() ? 0 : items.front().item.uid.value;
    }
    void open_window(std::size_t who, bool wait_for_copy) {
        queue(who, "market.open");
        harness.run(4);
        for (int waited = 0; wait_for_copy && waited < 120 && copy_seen(who) == 0; ++waited) {
            harness.run(1);
        }
        if (wait_for_copy) {
            ASSERT_NE(copy_seen(who), 0U) << names.at(who) << " never saw a listing";
        }
    }
    void list_sword(std::uint64_t price) {
        open_window(0, false);
        queue(0, "market.list " + std::to_string(sword) + " " + std::to_string(price));
        settle(*this, 6);
    }
    // Drops the listing `who` sees into its bag.
    void take(std::size_t who, std::uint32_t x = 3) {
        queue(who, "bag.put " + std::to_string(copy_seen(who)) + " " + std::to_string(x) + " 0 0");
    }

    std::optional<Json> record(const RecordKey& key) {
        const auto read = server().world().resource<engine_store::RecordStore>().read(key);
        EXPECT_TRUE(read.has_value());
        return read && *read ? std::optional<Json>((*read)->data) : std::nullopt;
    }
    std::optional<Json> sword_listing() {
        return record({.owner = "market/dev", .part = listing_part(gameplay_api::ItemUid{.value = sword})});
    }
    std::uint64_t balance(std::size_t who) {
        const auto read = gameplay_api::read_balance(server().world(), account_id(who));
        return read ? read->balance : 0;
    }
};

// Where the sword is and how much gold there is, read from the saved records (the truth after a restart).
struct Census {                         // NOLINT(bugprone-exception-escape): MSVC's std::map allocates when moved
    std::map<std::string, int> swords;  // place -> count
    std::uint64_t carried = 0;
    std::uint64_t balances = 0;
    [[nodiscard]] int sword_count() const {
        int count = 0;
        for (const auto& [place, found] : swords) {
            count += found;
        }
        return count;
    }
};

Census census(Session& session) {
    Census result;
    const auto count_items = [&](const std::optional<Json>& data, const std::string& place) {
        if (!data) {
            return;
        }
        for (const Json& item : data->at("items")) {
            if (item.at("base").get<std::string>() == "gold") {
                result.carried += item.at("quantity").get<std::uint64_t>();
            } else {
                EXPECT_EQ(item.at("uid").get<std::uint64_t>(), session.sword);
                ++result.swords[place];
            }
        }
    };
    for (std::size_t who = 0; who < session.players; ++who) {
        count_items(session.record({.owner = "character/" + character_id(who).value, .part = "bag"}), lower(who));
        count_items(session.record(gameplay_api::town_chest_key(account_id(who))), lower(who) + " chest");
        result.balances += session.balance(who);
    }
    count_items(session.sword_listing(), "market");
    return result;
}

// One sword, `fees` gold gone and no other change of the total.
void expect_conserved(Session& session, std::uint64_t fees) {
    const Census now = census(session);
    EXPECT_EQ(now.sword_count(), 1) << "the sword is in exactly one place";
    EXPECT_EQ(now.carried + now.balances, session.start_gold() - fees)
        << "carried " << now.carried << ", balances " << now.balances;
}

// The server saw no illegal line, and every connected client sees its bag as the server has it.
void expect_clients_agree(Session& session, std::initializer_list<std::size_t> connected) {
    EXPECT_TRUE(session.harness.server().rejected_lines().empty());
    for (const std::size_t who : connected) {
        EXPECT_EQ(session.harness.client(who).stats().refused_rollbacks, 0U);
        EXPECT_EQ(
            gameplay_api::container_record(gameplay_api::container_items(session.client(who).world(), bag_id(who)))
                .dump(),
            gameplay_api::container_record(gameplay_api::container_items(session.server().world(), bag_id(who))).dump())
            << names.at(who) << "'s bag";
    }
}

// What an outcome is made of, as one text: where the sword is, the gold, and which listing each client sees.
std::string outcome_fingerprint(Session& session) {
    const Census now = census(session);
    std::string text;
    for (const auto& [place, count] : now.swords) {
        text += place + ":" + std::to_string(count) + ";";
    }
    text += std::to_string(now.carried) + "/" + std::to_string(now.balances);
    for (std::size_t who = 0; who < session.players; ++who) {
        text += "/" + std::to_string(session.copy_seen(who));
    }
    return text;
}

// Instead of a fixed wait: at least `at_least` ticks, then on in steps of 8 until the outcome stayed the same for two
// steps in a row (a line that is late by the link's latency, jitter and resends is in well before that), at most 600
// ticks. The checks after it are the same; only the ticks nobody needed are gone (N7: the file took 63 s in
// native-debug, and a busy PC under ASan came near ctest's 1500 s).
void settle(Session& session, std::uint64_t at_least) {
    session.harness.run(at_least);
    std::string last = outcome_fingerprint(session);
    int steady = 0;
    for (int steps = 0; steps < 20 && steady < 2; ++steps) {
        session.harness.run(6);
        std::string now = outcome_fingerprint(session);
        steady = now == last ? steady + 1 : 0;
        last = std::move(now);
    }
}

class MarketNetwork : public testing::TestWithParam<float> {};

TEST_P(MarketNetwork, AListingSentTwiceListsOnceAndCostsOneFee) {
    Session session(GetParam());
    session.open_window(0, false);
    const std::string line = "market.list " + std::to_string(session.sword) + " 120";
    session.queue(0, line);
    session.queue(0, line);
    settle(session);
    const Census now = census(session);
    EXPECT_EQ(now.swords, (std::map<std::string, int>{{"market", 1}}));
    EXPECT_EQ(now.carried, session.start_gold() - 12) << "one fee of 12";
    expect_conserved(session, 12);
    expect_clients_agree(session, {0, 1});
}

TEST_P(MarketNetwork, TwoBuyersInTheSameTickOneGetsItAndTheSellerIsPaidOnce) {
    Session session(GetParam(), 11, &long_listings, 3);
    session.list_sword(120);
    session.open_window(1, true);
    session.open_window(2, true);
    session.take(1);
    session.take(2);
    settle(session);
    const Census now = census(session);
    EXPECT_EQ(now.sword_count(), 1);
    EXPECT_EQ(now.swords.count("bob") + now.swords.count("cid"), 1U) << "exactly one buyer has it";
    EXPECT_EQ(session.balance(0), 120U) << "paid once";
    expect_conserved(session, 12);
    expect_clients_agree(session, {0, 1});
}

TEST_P(MarketNetwork, AListingTakenBackAtOnceAndListedAgainShowsRightOnTheClients) {
    Session session(GetParam());
    session.list_sword(120);
    session.open_window(0, true);
    session.open_window(1, true);
    session.take(0, 3);
    session.harness.run(3);
    session.queue(0, "market.list " + std::to_string(session.sword) + " 70");
    settle(session);
    const auto seen = gameplay_api::container_items(session.client(1).world(), window_id(1));
    ASSERT_EQ(seen.size(), 1U) << "one copy, not the old and the new";
    session.take(1);
    settle(session);
    EXPECT_EQ(census(session).swords, (std::map<std::string, int>{{"bob", 1}}));
    EXPECT_EQ(session.balance(0), 70U);
    expect_conserved(session, 12 + 7);
    expect_clients_agree(session, {0, 1});
}

INSTANTIATE_TEST_SUITE_P(Links, MarketNetwork, testing::Values(0.0F, 0.08F));

// The races below are one test per case, each on its own session and seed, with the outcome pinned from a run: the
// outcome of a case is deterministic, and the pins keep both outcomes of a race in the list (a sweep that only ever
// bought, or only ever returned, would prove nothing). `at` is the case's delay in ticks.
struct Case {
    int at = 0;
};

std::string case_name(const testing::TestParamInfo<Case>& info) {
    return (info.param.at < 0 ? "Minus" : "Plus") + std::to_string(std::abs(info.param.at));
}

std::vector<Case> cases(int first, int last) {
    std::vector<Case> all;
    for (int at = first; at <= last; ++at) {
        all.push_back({at});
    }
    return all;
}

// 'Y' when the case's table says the purchase (or listing) happened, '.' when not.
bool pinned(const Case& found, const char* table, int first) {
    return table[found.at - first] == 'Y';
}

// The seller takes the listing back while a buyer buys: one of them wins, never both. `at` < 0: the seller goes first.
class TakeBackRace : public testing::TestWithParam<Case> {};

TEST_P(TakeBackRace, TheSellerTakesBackWhileABuyerBuys) {
    const int lead = GetParam().at;
    Session session(0.0F, 30 + static_cast<std::uint64_t>(lead + 6));
    session.list_sword(120);
    session.open_window(0, true);
    session.open_window(1, true);
    const std::size_t first = lead < 0 ? 0 : 1;
    session.take(first, 3);
    session.harness.run(static_cast<std::uint64_t>(std::abs(lead)));
    session.take(1 - first, 3);
    settle(session);
    const Census now = census(session);
    const bool came_back = now.swords.count("ada") == 1;
    const bool bought = now.swords.count("bob") == 1;
    EXPECT_NE(came_back, bought) << "lead " << lead;
    EXPECT_EQ(bought, pinned(GetParam(), "...YYYY", -3)) << "lead " << lead;
    EXPECT_EQ(session.balance(0), bought ? 120U : 0U) << "lead " << lead;
    expect_conserved(session, 12);
    expect_clients_agree(session, {0, 1});
}

INSTANTIATE_TEST_SUITE_P(Leads, TakeBackRace, testing::ValuesIn(cases(-3, 3)), case_name);

// The listing ends `at` ticks after the buyer's drop was sent: bought or returned to the seller's chest, never both.
class EndsUnderBuyerRace : public testing::TestWithParam<Case> {};

TEST_P(EndsUnderBuyerRace, AListingThatEndsUnderABuyerIsBoughtOrReturnedNeverBoth) {
    const int early = GetParam().at;
    Session session(0.0F, 50 + static_cast<std::uint64_t>(early + 8), &short_listings);
    session.open_window(1, false);
    session.open_window(0, false);
    // A listing ends at a whole second of the market's clock, so a listing is 0 to 1 s long, by where the clock is.
    // Put the clock 0.7 s into a second: this listing lasts 19 ticks (the test moves the clock, not the module).
    MarketClock& clock = session.server().world().resource<MarketClock>();
    clock.seconds = std::floor(clock.seconds) + 0.7;
    session.queue(0, "market.list " + std::to_string(session.sword) + " 120");
    for (int waited = 0; waited < 60 && session.copy_seen(1) == 0; ++waited) {
        session.harness.run(1);
    }
    const auto listed = session.sword_listing();
    ASSERT_TRUE(listed.has_value());
    const auto listing = listing_from_record(*listed);
    ASSERT_TRUE(listing.has_value());
    ASSERT_NE(session.copy_seen(1), 0U);
    const std::uint64_t copy = session.copy_seen(1);
    // Wait until `early` ticks before the end (the market runs at 64 ticks a second).
    const auto ticks_left = [&] {
        return (static_cast<double>(listing->expires_at) - session.server().world().resource<MarketClock>().seconds) *
               64.0;
    };
    while (ticks_left() > static_cast<double>(early)) {
        session.harness.run(1);
    }
    session.queue(1, "bag.put " + std::to_string(copy) + " 3 0 0");
    settle(session);
    const Census now = census(session);
    const bool sold = now.swords.count("bob") == 1;
    const bool went_home = now.swords.count("ada chest") == 1;
    EXPECT_NE(sold, went_home) << "early " << early;
    EXPECT_EQ(sold, pinned(GetParam(), ".......YYY", -1)) << "early " << early;
    EXPECT_EQ(session.balance(0), sold ? 120U : 0U) << "early " << early;
    expect_conserved(session, 12);
    expect_clients_agree(session, {0, 1});
}

INSTANTIATE_TEST_SUITE_P(Early, EndsUnderBuyerRace, testing::ValuesIn(cases(-1, 8)), case_name);

// The buyer's connection ends `at` ticks after the drop was sent: one purchase or none.
class BuyerDisconnectRace : public testing::TestWithParam<Case> {};

TEST_P(BuyerDisconnectRace, ABuyerDisconnectingRightAfterBuyingLeavesOnePurchaseOrNone) {
    const int delay = GetParam().at;
    Session session(0.0F, 20 + static_cast<std::uint64_t>(delay));
    session.list_sword(120);
    session.open_window(1, true);
    session.take(1);
    session.harness.run(static_cast<std::uint64_t>(delay));
    session.disconnect(1);
    settle(session);
    const Census now = census(session);
    const bool sold = now.swords.count("bob") == 1;
    EXPECT_EQ(now.swords.count(sold ? "bob" : "market"), 1U) << "delay " << delay;
    EXPECT_EQ(sold, pinned(GetParam(), "....YYY", 0)) << "delay " << delay;
    EXPECT_EQ(session.balance(0), sold ? 120U : 0U) << "delay " << delay;
    expect_conserved(session, 12);
}

INSTANTIATE_TEST_SUITE_P(Delays, BuyerDisconnectRace, testing::ValuesIn(cases(0, 6)), case_name);

// The seller's connection ends `at` ticks after the listing line was sent: one listing or none.
class SellerDisconnectRace : public testing::TestWithParam<Case> {};

TEST_P(SellerDisconnectRace, ASellerDisconnectingRightAfterListingLeavesOneListingOrNone) {
    const int delay = GetParam().at;
    Session session(0.0F, 70 + static_cast<std::uint64_t>(delay));
    session.open_window(0, false);
    session.queue(0, "market.list " + std::to_string(session.sword) + " 120");
    session.harness.run(static_cast<std::uint64_t>(delay));
    session.disconnect(0);
    settle(session);
    const bool on_market = census(session).swords.count("market") == 1;
    EXPECT_EQ(on_market, pinned(GetParam(), ".....YY", 0)) << "delay " << delay;
    expect_conserved(session, on_market ? 12 : 0);
}

INSTANTIATE_TEST_SUITE_P(Delays, SellerDisconnectRace, testing::ValuesIn(cases(0, 6)), case_name);

}  // namespace
}  // namespace retreat::modules_market
