// Item moves between containers over the network (new in C++; the Rust build checked items only in one process):
// a client drags items between its bag and a second container and splits a stack while the link has latency, jitter
// and loss, and no item is ever lost or duplicated. A real server and client joined by the engine's in-process network
// (NetHarness). The server holds the records; the second container is a hand-made chest with its own drop command
// (the town chest module is not linked here: modules never depend on each other).
#include <gtest/gtest.h>

#include <algorithm>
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
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_grid_inventory/module.hpp"

namespace retreat::modules_grid_inventory {
namespace {

using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlacedItem;

gameplay_api::CharacterId ada_id() {
    return gameplay_api::CharacterId{.value = "ada-1"};
}

gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.size = gameplay_api::UVec2{1, 3};
    sword.max_stack = 1;
    sword.color = {0.5F, 0.5F, 0.5F};
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = gameplay_api::UVec2{1, 1};
    gold.max_stack = 100;
    gold.color = {0.9F, 0.8F, 0.2F};
    gameplay_api::GridItemCatalog data;
    data.bases = {sword, gold};
    data.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    return data;
}

engine_api::CommandResult box_put(engine_api::World& world, const engine_api::CommandArgs& args) {
    return gameplay_api::put_request(world, args, "box.put", ContainerKind::Chest);
}

void items_game(engine_api::App& app) {
    engine_api::World& world = app.world();
    world.insert_resource(engine_store::RecordStore::in_memory());
    world.insert_resource(engine_api::SimulationRng::from_seed(1));
    world.insert_resource(catalog());
    install_grid_inventory(app);
    engine_api::register_command(app, "box.put", "box.put <uid> <x> <y> <0|1>", &box_put);
    engine_api::allow_client_command(app, "box.put");
}

gameplay_api::ContainerId bag_id() {
    return gameplay_api::container_id(ContainerKind::Bag, ada_id());
}
gameplay_api::ContainerId box_id() {
    return gameplay_api::container_id(ContainerKind::Chest, ada_id());
}

// Every item of both containers as (uid, base, quantity), sorted by uid: what must never be lost or duplicated.
std::vector<std::tuple<std::uint64_t, std::string, std::uint32_t>> inventory(engine_api::App& app) {
    std::vector<std::tuple<std::uint64_t, std::string, std::uint32_t>> all;
    for (const gameplay_api::ContainerId& id : {bag_id(), box_id()}) {
        for (const PlacedItem& placed : gameplay_api::container_items(app.world(), id)) {
            all.emplace_back(placed.item.uid.value, placed.item.base, placed.item.quantity);
        }
    }
    std::ranges::sort(all);
    return all;
}

std::uint32_t total_of(const std::vector<std::tuple<std::uint64_t, std::string, std::uint32_t>>& all,
                       const std::string& base) {
    std::uint32_t total = 0;
    for (const auto& [uid, item_base, quantity] : all) {
        total += item_base == base ? quantity : 0;
    }
    return total;
}

std::size_t entities_with_uid(engine_api::App& app, std::uint64_t uid) {
    std::size_t found = 0;
    for (const engine_api::Entity entity : app.world().holders_of<gameplay_api::GridItem>()) {
        found += app.world().get<const gameplay_api::GridItem>(entity).uid.value == uid ? 1 : 0;
    }
    return found;
}

// The saved record of every container equals what the world holds (the saved copy is the truth after a restart).
void expect_records_match_world(engine_api::App& server) {
    for (const gameplay_api::ContainerId& id : {bag_id(), box_id()}) {
        const auto container = gameplay_api::container_of(server.world(), id);
        if (!container.has_value()) {
            FAIL() << "container is empty";
        }
        const auto record =
            server.world().resource<engine_store::RecordStore>().read(gameplay_api::container_key(*container));
        if (!record.has_value()) {
            FAIL() << "record is empty";
        }
        const auto items = gameplay_api::container_items(server.world(), id);
        if (!record->has_value()) {
            EXPECT_TRUE(items.empty()) << "no record for " << id.value << " that holds items";
            continue;
        }
        EXPECT_EQ((*record)->data.dump(),
                  gameplay_api::container_record(gameplay_api::container_items(server.world(), id)).dump())
            << id.value;
    }
}

struct Session {
    engine_netcore::NetHarness harness;

    static engine_netcore::HarnessConfig config(float loss) {
        engine_netcore::HarnessConfig made;
        // A short link (2 ticks, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
        // seconds.
        made.margin_ticks = 2;
        made.seed = 11;
        made.up = {.latency_ticks = 2, .jitter_ticks = 1, .loss = loss};
        made.down = made.up;
        made.allowed_commands = {"bag.put", "bag.split", "box.put"};
        return made;
    }

    explicit Session(float loss) : harness(config(loss), 1, &items_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        engine_api::World& world = harness.server_app().world();
        const gameplay_api::PlayerId player{.value = harness.client(0).id()};
        const auto body = world.spawn_named("character_ada-1_1");
        EXPECT_TRUE(body.has_value());
        world.add<gameplay_api::PlayerId>(*body, player);
        world.add<gameplay_api::PlayingCharacter>(
            *body, gameplay_api::PlayingCharacter{.id = ada_id(), .name = "Ada", .account = {.value = "ada"}});
        world.add<engine_api::Transform>(*body, engine_api::Transform{});
        EXPECT_TRUE(until([&] { return harness.client_app(0).world().find_by_name("character_ada-1_1").has_value(); }));
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = box_id(),
                                        .kind = ContainerKind::Chest,
                                        .title = "Box",
                                        .layout = gameplay_api::ContainerLayout::grid(4, 4, 0),
                                        .character = ada_id(),
                                        .only_in_safe_area = false,
                                        .drop_command = "box.put",
                                        .record_owner = gameplay_api::character_record_owner(ada_id()),
                                        .record_part = "box"},
            player, std::nullopt);
        harness.run(6);
        gameplay_api::GridItem sword;
        sword.base = "sword";
        sword.rarity = "common";
        sword.quantity = 1;
        sword.size = gameplay_api::UVec2{1, 3};
        const auto added = gameplay_api::add_to_container(
            world, player, bag_id(),
            gameplay_api::NewItems{.unique = {sword, sword},
                                   .stack = gameplay_api::StackAmount{.base = "gold", .quantity = 150}},
            {});
        EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        EXPECT_TRUE(until([&] { return inventory(harness.client_app(0)).size() == 4U; }, 300))
            << "the client never saw its items";
    }

    // Runs on until `done`, at most `limit` ticks (a wait that ends by the state, not by a guess of how long it takes).
    template <class Done>
    [[nodiscard]] bool until(const Done& done, int limit = 150) {
        for (int i = 0; i < limit && !done(); ++i) {
            harness.step();
        }
        return done();
    }

    void line(const std::string& text) {
        const auto result = engine_api::run_command_line(harness.client_app(0).world(), text);
        EXPECT_TRUE(result.has_value()) << text << ": " << (result ? "" : result.error().message);
    }
};

// The uid of the first item of `base` in container `id` on a machine (0: none).
std::uint64_t first_of(engine_api::App& app, const gameplay_api::ContainerId& id, const std::string& base,
                       std::uint32_t exact_quantity = 0) {
    for (const PlacedItem& placed : gameplay_api::container_items(app.world(), id)) {
        if (placed.item.base == base && (exact_quantity == 0 || placed.item.quantity == exact_quantity)) {
            return placed.item.uid.value;
        }
    }
    return 0;
}

// The serial of the character's last item notice on the server (0: never refused anything).
std::uint32_t notice_serial(engine_api::App& server) {
    const auto body = server.world().find_by_name("character_ada-1_1");
    const auto* notice = body ? server.world().try_get<const gameplay_api::ItemNotice>(*body) : nullptr;
    return notice == nullptr ? 0U : notice->serial;
}

void expect_moves_keep_every_item(float loss) {
    Session session(loss);
    engine_api::App& server = session.harness.server_app();
    engine_api::App& client = session.harness.client_app(0);
    const auto before = inventory(server);
    ASSERT_EQ(before.size(), 4U) << "two swords and two gold stacks";
    ASSERT_EQ(inventory(client), before) << "the client sees its own items";
    ASSERT_EQ(total_of(before, "gold"), 150U);

    const std::uint64_t sword_a = first_of(client, bag_id(), "sword");
    ASSERT_NE(sword_a, 0U);
    const std::uint64_t stack = first_of(client, bag_id(), "gold", 100);
    ASSERT_NE(stack, 0U);
    // Into the box, split a stack, move the other sword within the bag, and one item back.
    // Each step waits until the server has done it and this client sees it (the next line names what it sees).
    const auto box_size = [&] { return gameplay_api::container_items(server.world(), box_id()).size(); };
    session.line("box.put " + std::to_string(sword_a) + " 0 0 0");
    ASSERT_TRUE(session.until([&] { return box_size() == 1U && first_of(client, bag_id(), "sword") != sword_a; }));
    session.line("bag.split " + std::to_string(stack) + " 30");
    ASSERT_TRUE(session.until([&] { return first_of(client, bag_id(), "gold", 30) != 0U; }));
    const std::uint64_t sword_b = first_of(client, bag_id(), "sword");
    ASSERT_NE(sword_b, 0U);
    session.line("bag.put " + std::to_string(sword_b) + " 4 1 1");
    ASSERT_TRUE(session.until([&] {
        const auto placed = gameplay_api::placed_item(server.world(), ItemUid{.value = sword_b});
        return placed.has_value() && placed->place.x == 4U;
    }));
    const std::uint64_t small_stack = first_of(client, bag_id(), "gold", 30);
    ASSERT_NE(small_stack, 0U);
    session.line("box.put " + std::to_string(small_stack) + " 2 0 0");
    ASSERT_TRUE(session.until([&] { return box_size() == 2U; }));
    session.line("bag.put " + std::to_string(sword_a) + " 7 0 0");
    ASSERT_TRUE(session.until([&] { return box_size() == 1U; }));
    ASSERT_TRUE(session.until([&] { return inventory(client) == inventory(server); }));
    session.harness.run(6);  // nothing more happens

    const auto after = inventory(server);
    EXPECT_EQ(total_of(after, "gold"), 150U) << "no gold lost or made";
    EXPECT_EQ(total_of(after, "sword"), 2U);
    EXPECT_EQ(after.size(), 5U) << "the split made exactly one new item";
    for (const auto& [uid, base, quantity] : after) {
        EXPECT_EQ(entities_with_uid(server, uid), 1U) << "uid " << uid << " is one entity on the server";
        EXPECT_EQ(entities_with_uid(client, uid), 1U) << "uid " << uid << " is one entity on the client";
    }
    for (const auto& [uid, base, quantity] : before) {
        EXPECT_TRUE(std::ranges::any_of(after, [&](const auto& item) { return std::get<0>(item) == uid; }))
            << "uid " << uid << " is still there";
    }
    EXPECT_EQ(inventory(client), after) << "the client agrees with the server";
    EXPECT_EQ(gameplay_api::container_items(server.world(), box_id()).size(), 1U) << "the small stack waits in the box";
    expect_records_match_world(server);
    // No line of this run was refused, and every item is where it was put.
    EXPECT_EQ(notice_serial(server), 0U) << "a move was refused";
    const auto placed_sword = gameplay_api::placed_item(server.world(), ItemUid{.value = sword_b});
    if (!placed_sword.has_value()) {
        FAIL() << "placed_sword is empty";
    }
    EXPECT_EQ(placed_sword->place.container, bag_id());
    EXPECT_EQ(placed_sword->place.x, 4U);
    EXPECT_TRUE(placed_sword->place.rotated);
    const auto placed_a = gameplay_api::placed_item(server.world(), ItemUid{.value = sword_a});
    const auto placed_small = gameplay_api::placed_item(server.world(), ItemUid{.value = small_stack});
    if (!placed_a.has_value() || !placed_small.has_value()) {
        FAIL() << "a moved item is gone";
    }
    EXPECT_EQ(placed_a->place.container, bag_id());
    EXPECT_EQ(placed_small->place.container, box_id());
    EXPECT_TRUE(session.harness.server().rejected_lines().empty());
    EXPECT_EQ(session.harness.client(0).stats().refused_rollbacks, 0U);
}

TEST(GridInventoryNetwork, MovesBetweenContainersKeepEveryItemUnderLatency) {
    expect_moves_keep_every_item(0.0F);
}

TEST(GridInventoryNetwork, MovesBetweenContainersKeepEveryItemUnderLatencyAndLoss) {
    expect_moves_keep_every_item(0.08F);
}

TEST(GridInventoryNetwork, ARefusedMoveChangesNothingOnEitherMachine) {
    Session session(0.0F);
    engine_api::App& server = session.harness.server_app();
    const auto before = inventory(server);
    // Out of the box's 4 x 4 cells: refused by the server as a notice, nothing moves.
    const std::uint64_t sword = first_of(session.harness.client_app(0), bag_id(), "sword");
    session.line("box.put " + std::to_string(sword) + " 9 9 0");
    session.line("box.put 999999 0 0 0");
    EXPECT_TRUE(session.until([&] { return notice_serial(server) > 0U; }));
    session.harness.run(12);  // the second refusal, and anything that was wrongly moved, has come by now
    EXPECT_EQ(inventory(server), before);
    EXPECT_EQ(inventory(session.harness.client_app(0)), before);
    EXPECT_GT(notice_serial(server), 0U) << "the refusals were told to the player";
    expect_records_match_world(server);
}

}  // namespace
}  // namespace retreat::modules_grid_inventory
