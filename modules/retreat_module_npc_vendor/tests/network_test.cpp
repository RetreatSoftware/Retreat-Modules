// The vendor over the network (new in C++; the Rust build checked it in the crawler testbed): a client buys and sells
// through the shop window while the link has latency, jitter and loss, and no gold or item is ever lost, made or
// copied: a purchase or a sale happens once or not at all, also when two buys race for the same gold and when the
// player disconnects right after asking. A real server and client joined by the engine's in-process network
// (NetHarness); the bag's drop command is the contract's `put_request` (grid_inventory is not linked: modules never
// depend on each other).
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_module_npc_vendor/module.hpp"

namespace retreat::modules_npc_vendor {
namespace {

using gameplay_api::ContainerKind;
using gameplay_api::PlacedItem;

gameplay_api::CharacterId ada_id() {
    return gameplay_api::CharacterId{.value = "ada-1"};
}
gameplay_api::AccountId ada_account() {
    return gameplay_api::AccountId{.value = "ada"};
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

engine_api::CommandResult bag_put(engine_api::World& world, const engine_api::CommandArgs& args) {
    return gameplay_api::put_request(world, args, "bag.put", ContainerKind::Bag);
}

void vendor_game(engine_api::App& app) {
    engine_api::World& world = app.world();
    world.insert_resource(engine_store::RecordStore::in_memory());
    world.insert_resource(engine_api::SimulationRng::from_seed(1));
    gameplay_api::GridItemCatalog catalog;
    catalog.bases = {base_of("short_sword", 1, 3, 1), base_of("cap", 2, 2, 1), base_of("gold", 1, 1, 1000)};
    catalog.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    world.insert_resource(std::move(catalog));
    NpcVendorConfig config;
    config.stock = {StockItem{.base = "short_sword", .rarity = "common", .level = 1}};
    config.base_values = {{"short_sword", 40}, {"cap", 20}};
    config.sell_percent = 50;
    world.insert_resource(std::move(config));
    install_npc_vendor(app);
    engine_api::register_command(app, "bag.put", "bag.put <uid> <x> <y> <0|1>", &bag_put);
    engine_api::allow_client_command(app, "bag.put");
    world.resource<gameplay_api::ServiceSpots>().spots = {
        gameplay_api::ServiceSpot{.kind = std::string(vendor_spot_kind), .position = {}, .radius = 3.0F}};
}

gameplay_api::ContainerId bag_id() {
    return gameplay_api::container_id(ContainerKind::Bag, ada_id());
}
gameplay_api::ContainerId shop_id() {
    return gameplay_api::container_id(ContainerKind::Vendor, ada_id());
}

// What the player has in total, in gold: carried gold, the safe balance, and what the items are worth to the vendor's
// sale price (sword 40, cap 10 when sold): a purchase or a sale only moves value between them.
struct Wealth {
    std::uint64_t carried = 0;
    std::uint64_t balance = 0;
    std::uint32_t swords = 0;
    std::uint32_t caps = 0;
    [[nodiscard]] std::uint64_t total() const {
        return carried + balance + std::uint64_t{40} * swords + std::uint64_t{10} * caps;
    }
    [[nodiscard]] bool operator==(const Wealth&) const = default;
};

// The bag alone, as a machine sees it (a client has no records, so no balance).
Wealth bag_of(engine_api::App& machine);

Wealth wealth_of(engine_api::App& server) {
    Wealth wealth = bag_of(server);
    const auto balance = gameplay_api::read_balance(server.world(), ada_account());
    wealth.balance = balance ? balance->balance : 0;
    return wealth;
}

Wealth bag_of(engine_api::App& machine) {
    Wealth wealth;
    for (const PlacedItem& placed : gameplay_api::container_items(machine.world(), bag_id())) {
        if (placed.item.base == "gold") {
            wealth.carried += placed.item.quantity;
        } else if (placed.item.base == "short_sword") {
            wealth.swords += placed.item.quantity;
        } else if (placed.item.base == "cap") {
            wealth.caps += placed.item.quantity;
        }
    }
    return wealth;
}

std::size_t entities_with_uid(engine_api::App& app, std::uint64_t uid) {
    std::size_t found = 0;
    for (const engine_api::Entity entity : app.world().holders_of<gameplay_api::GridItem>()) {
        found += app.world().get<const gameplay_api::GridItem>(entity).uid.value == uid ? 1 : 0;
    }
    return found;
}

// Every saved bag record equals what the world holds (the saved copy is the truth after a restart).
void expect_bag_record_matches_world(engine_api::App& server) {
    const auto container = gameplay_api::container_of(server.world(), bag_id());
    ASSERT_TRUE(container.has_value());
    const auto record =
        server.world().resource<engine_store::RecordStore>().read(gameplay_api::container_key(*container));
    ASSERT_TRUE(record.has_value());
    const auto items = gameplay_api::container_items(server.world(), bag_id());
    if (!record->has_value()) {
        EXPECT_TRUE(items.empty());
        return;
    }
    EXPECT_EQ((*record)->data.dump(), gameplay_api::container_record(items).dump());
}

struct Session {
    engine_netcore::NetHarness harness;

    static engine_netcore::HarnessConfig config(float loss, std::uint64_t seed) {
        engine_netcore::HarnessConfig made;
        // A short link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
        // seconds.
        made.margin_ticks = 2;
        made.seed = seed;
        made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"vendor.open", "vendor.close", "vendor.sell", "bag.put"};
        return made;
    }

    // Ada at the vendor with `gold` carried, a cap in the bag when `with_cap`, and `balance` safe.
    Session(float loss, std::uint32_t gold, std::uint64_t balance, bool with_cap, std::uint64_t seed = 11)
        : harness(config(loss, seed), 1, &vendor_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        engine_api::World& world = harness.server_app().world();
        const gameplay_api::PlayerId player{.value = harness.client(0).id()};
        const auto body = world.spawn_named("character_ada-1_1");
        EXPECT_TRUE(body.has_value());
        world.add<gameplay_api::PlayerId>(*body, player);
        world.add<gameplay_api::PlayingCharacter>(
            *body, gameplay_api::PlayingCharacter{.id = ada_id(), .name = "Ada", .account = ada_account()});
        world.add<engine_api::Transform>(*body, engine_api::Transform{.translation = {0.0F, 0.9F, 0.0F}});
        harness.run(4);
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = bag_id(),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(6, 6, 0),
                                        .character = ada_id(),
                                        .only_in_safe_area = false,
                                        .drop_command = "bag.put",
                                        .record_owner = gameplay_api::character_record_owner(ada_id()),
                                        .record_part = "bag"},
            player, std::nullopt);
        gameplay_api::NewItems items{.unique = {}, .stack = std::nullopt};
        if (gold > 0) {
            items.stack = gameplay_api::StackAmount{.base = "gold", .quantity = gold};
        }
        if (with_cap) {
            items.unique.push_back(gameplay_api::GridItem{.uid = {},
                                                          .base = "cap",
                                                          .rarity = "common",
                                                          .affixes = {},
                                                          .level_requirement = 1,
                                                          .quantity = 1,
                                                          .size = gameplay_api::UVec2{2, 2}});
        }
        const auto added = gameplay_api::add_to_container(world, player, bag_id(), std::move(items), {});
        EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        if (balance > 0) {
            EXPECT_TRUE(world.resource<engine_store::RecordStore>()
                            .put(gameplay_api::balance_key(ada_account()), 1, gameplay_api::balance_record(balance))
                            .has_value());
        }
        // Until the client has its bag as the server has it (the initial gold, or the cap), at most 120 ticks.
        for (int waited = 0; waited < 120 && !(bag_of(client()) == bag_of(server()) && bag_of(server()).total() > 0);
             ++waited) {
            harness.run(1);
        }
    }

    // Runs on until the server's wealth and the client's bag stayed the same for two steps in a row (a line that is
    // late by the link's latency, jitter and resends is in well before that), at most 120 ticks.
    void settle() {
        harness.run(8);
        auto last = std::pair{wealth_of(server()), bag_of(client())};
        int steady = 0;
        for (int steps = 0; steps < 20 && steady < 2; ++steps) {
            harness.run(6);
            auto now = std::pair{wealth_of(server()), bag_of(client())};
            steady = now == last ? steady + 1 : 0;
            last = now;
        }
    }

    engine_api::App& server() {
        return harness.server_app();
    }
    engine_api::App& client() {
        return harness.client_app(0);
    }
    void queue(const std::string& line) {
        harness.client(0).queue_input(line);
    }
    // The first shop copy as the client sees it (0: none yet).
    [[nodiscard]] std::uint64_t copy_seen_by_client() {
        const auto items = gameplay_api::container_items(client().world(), shop_id());
        return items.empty() ? 0 : items.front().item.uid.value;
    }
    [[nodiscard]] std::uint64_t first_in_bag(const std::string& base) {
        for (const PlacedItem& placed : gameplay_api::container_items(client().world(), bag_id())) {
            if (placed.item.base == base) {
                return placed.item.uid.value;
            }
        }
        return 0;
    }
    // Opens the shop and waits until the client sees its copy.
    void open_shop() {
        queue("vendor.open");
        for (int waited = 0; waited < 120 && copy_seen_by_client() == 0; ++waited) {
            harness.run(1);
        }
        ASSERT_NE(copy_seen_by_client(), 0U) << "the client never saw the shop";
    }
};

void expect_clean(Session& session) {
    EXPECT_TRUE(session.harness.server().rejected_lines().empty());
    EXPECT_EQ(session.harness.client(0).stats().refused_rollbacks, 0U);
    expect_bag_record_matches_world(session.server());
    for (const PlacedItem& placed : gameplay_api::container_items(session.server().world(), bag_id())) {
        EXPECT_EQ(entities_with_uid(session.server(), placed.item.uid.value), 1U) << "one entity per uid";
        EXPECT_EQ(entities_with_uid(session.client(), placed.item.uid.value), 1U) << "one entity per uid, client";
    }
}

class VendorNetwork : public testing::TestWithParam<float> {};

TEST_P(VendorNetwork, ABuyUnderLatencyMovesTheGoldIntoTheSwordOnceAndTheClientAgrees) {
    Session session(GetParam(), 100, 50, false);
    const Wealth before = wealth_of(session.server());
    ASSERT_EQ(before.total(), 150U);
    session.open_shop();
    session.queue("bag.put " + std::to_string(session.copy_seen_by_client()) + " 3 0 0");
    session.settle();
    const Wealth after = wealth_of(session.server());
    EXPECT_EQ(after, (Wealth{.carried = 60, .balance = 50, .swords = 1, .caps = 0}));
    EXPECT_EQ(after.total(), before.total()) << "value is only moved";
    EXPECT_EQ(bag_of(session.client()), bag_of(session.server())) << "the client agrees with the server";
    EXPECT_NE(session.copy_seen_by_client(), 0U) << "the stock is unlimited";
    expect_clean(session);
}

TEST_P(VendorNetwork, TwoBuysInTheSameTickForGoldForOneSwordBuyOnlyOnce) {
    // 50 gold carried, no balance: the first buy takes 40, the second finds 10 and is refused.
    Session session(GetParam(), 50, 0, false);
    session.open_shop();
    const std::string copy = std::to_string(session.copy_seen_by_client());
    session.queue("bag.put " + copy + " 3 0 0");
    session.queue("bag.put " + copy + " 4 0 0");
    session.settle();
    EXPECT_EQ(wealth_of(session.server()), (Wealth{.carried = 10, .balance = 0, .swords = 1, .caps = 0}));
    EXPECT_EQ(bag_of(session.client()), bag_of(session.server()));
    expect_clean(session);
}

TEST_P(VendorNetwork, ACarriedGoldAndBalanceBuyPaysOnceFromBoth) {
    // 15 carried and 30 safe for a 40 sword: the 15 first, then 25 from the balance, in one write.
    Session session(GetParam(), 15, 30, false);
    session.open_shop();
    session.queue("bag.put " + std::to_string(session.copy_seen_by_client()) + " 2 0 0");
    session.settle();
    EXPECT_EQ(wealth_of(session.server()), (Wealth{.carried = 0, .balance = 5, .swords = 1, .caps = 0}));
    expect_clean(session);
}

TEST_P(VendorNetwork, ASaleRemovesTheItemAndPaysTheBalanceOnce) {
    Session session(GetParam(), 0, 7, true);
    session.open_shop();
    const std::uint64_t cap = session.first_in_bag("cap");
    ASSERT_NE(cap, 0U);
    // Selling twice: the second finds no item.
    session.queue("vendor.sell " + std::to_string(cap) + " 0 0 0");
    session.queue("vendor.sell " + std::to_string(cap) + " 0 0 0");
    session.settle();
    EXPECT_EQ(wealth_of(session.server()), (Wealth{.carried = 0, .balance = 17, .swords = 0, .caps = 0}));
    EXPECT_EQ(bag_of(session.client()), bag_of(session.server()));
    expect_clean(session);
}

TEST_P(VendorNetwork, ABuyThatCannotBePaidChangesNothingOnEitherMachine) {
    Session session(GetParam(), 30, 5, false);
    const Wealth before = wealth_of(session.server());
    session.open_shop();
    session.queue("bag.put " + std::to_string(session.copy_seen_by_client()) + " 3 0 0");
    session.settle();
    EXPECT_EQ(wealth_of(session.server()), before);
    EXPECT_EQ(bag_of(session.client()), bag_of(session.server()));
    const auto body = session.server().world().find_by_name("character_ada-1_1");
    ASSERT_TRUE(body.has_value());
    const auto* notice = session.server().world().try_get<const gameplay_api::ItemNotice>(*body);
    ASSERT_NE(notice, nullptr);
    EXPECT_EQ(notice->text, "that costs 40 gold; you have 30 carried and 5 safe");
    expect_clean(session);
}

INSTANTIATE_TEST_SUITE_P(Links, VendorNetwork, testing::Values(0.0F, 0.08F));

// The player closes the connection `delay` ticks after asking to buy: the server saw the line or it did not, and
// either way the gold and the sword are one purchase or none, never a half. One test per delay, each on its own seed;
// the outcome of each is pinned from a run (the delays cover both: the line arrives, or it is cut off).
class DisconnectRace : public testing::TestWithParam<int> {};

TEST_P(DisconnectRace, ADisconnectRightAfterAskingToBuyLeavesOnePurchaseOrNone) {
    const int delay = GetParam();
    Session session(0.0F, 100, 50, false, 20 + static_cast<std::uint64_t>(delay));
    session.open_shop();
    session.queue("bag.put " + std::to_string(session.copy_seen_by_client()) + " 3 0 0");
    session.harness.run(static_cast<std::uint64_t>(delay));
    session.harness.client(0).close(session.client().world());
    session.settle();
    const Wealth after = wealth_of(session.server());
    const bool bought_once = after == Wealth{.carried = 60, .balance = 50, .swords = 1, .caps = 0};
    const bool nothing = after == Wealth{.carried = 100, .balance = 50, .swords = 0, .caps = 0};
    EXPECT_TRUE(bought_once || nothing) << "delay " << delay << ": carried " << after.carried << ", balance "
                                        << after.balance << ", swords " << after.swords;
    EXPECT_EQ(bought_once, "....YYY"[delay] == 'Y') << "delay " << delay;
    expect_bag_record_matches_world(session.server());
}

INSTANTIATE_TEST_SUITE_P(Delays, DisconnectRace, testing::Range(0, 7));

}  // namespace
}  // namespace retreat::modules_npc_vendor
