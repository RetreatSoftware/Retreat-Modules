// World loot over the network (new in C++; the Rust build checked it in the crawler testbed), under latency, jitter and
// loss: two players going for the same ground item or chest get exactly one window and one refusal; looting a corpse
// keeps its record and the bag in step; a player who disconnects in the middle loses and duplicates nothing. A real
// server and two clients joined by the engine's in-process network (NetHarness). `test.take` stands in for the bag
// module's `bag.put`.
#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

#include "harness.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/acting.hpp"

namespace retreat::modules_world_loot {
namespace {

namespace api = engine_api;
using testing::bag_id;
using testing::loot_id;
using testing::sword;

// `test.take <uid>`: the sender moves an item into their bag (what a drag to the bag does).
api::CommandResult take_command(api::World& world, const api::CommandArgs& args) {
    const auto uid = args.parse<std::uint64_t>(0, "uid");
    if (!uid) {
        return std::unexpected(uid.error());
    }
    if (!gameplay_api::route_request(world, "test.take " + std::to_string(*uid))) {
        return api::CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected(args.failure("not playing"));
    }
    const auto bag = gameplay_api::container_id(testing::ContainerKind::Bag, playing->character.id);
    const auto row = static_cast<std::uint32_t>(gameplay_api::container_items(world, bag).size());
    if (const auto moved = gameplay_api::move_item(world, *player, {*uid}, bag, row, 0, false); !moved) {
        gameplay_api::show_item_notice(world, playing->entity, moved.error().message);
    }
    return api::CommandOutcome::proceed();
}

void loot_game(api::App& app, bool safe) {
    api::World& world = app.world();
    world.insert_resource(engine_store::RecordStore::in_memory());
    world.insert_resource(api::SimulationRng::from_seed(1));
    world.insert_resource(testing::catalog());
    // Short channels: a test takes 0.1 s, so it cannot run the 3 s chest and 4 s corpse channels of the defaults (the
    // rules are the same at any length).
    WorldLootConfig config;
    config.chest_seconds = 0.3F;
    config.drop_seconds = 0.2F;
    config.corpse_seconds = 0.3F;
    world.insert_resource(std::move(config));
    install_world_loot(app);
    api::register_command(app, "test.take", "test.take <uid>", &take_command);
    api::allow_client_command(app, "test.take");
    world.insert_resource(testing::areas(safe));
}
void safe_game(api::App& app) {
    loot_game(app, true);
}
void dangerous_game(api::App& app) {
    loot_game(app, false);
}

engine_netcore::HarnessConfig link(float loss) {
    engine_netcore::HarnessConfig made;
    // A short link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate seconds.
    made.margin_ticks = 2;
    made.seed = 11;
    made.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = loss};
    made.down = made.up;
    made.allowed_commands = {"loot.open", "loot.close", "test.take"};
    return made;
}

struct Session {
    engine_netcore::NetHarness harness;
    std::vector<std::string> names{"ada", "bob"};
    std::vector<api::Entity> bodies;

    Session(float loss, engine_netcore::HarnessGame game) : harness(link(loss), 2, game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        for (std::size_t i = 0; i < names.size(); ++i) {
            const gameplay_api::PlayerId player{.value = harness.client(i).id()};
            bodies.push_back(testing::spawn_body(server(), gameplay_api::player_entity_name(player), names[i], player,
                                                 static_cast<float>(i) * 0.5F));
        }
    }
    api::World& server() {
        return harness.server_app().world();
    }
    api::Entity pile(std::vector<gameplay_api::GridItem> items, gameplay_api::LootLook look) {
        return gameplay_api::spawn_loot_pile(server(), "rat_1", "Rat's loot", look, 2.0F, {1.0F, 0.0F, 0.0F},
                                             std::move(items));
    }
    void send(std::size_t client, const std::string& line) {
        harness.client(client).queue_input(line);
    }
    void run(int ticks) {
        harness.run(static_cast<std::uint64_t>(ticks));
    }
    // Runs on until `done`, at most `limit` ticks (a wait that ends by the state, not by a guess of how long it takes).
    template <class Done>
    [[nodiscard]] bool until(Done done, int limit = 120) {
        for (int i = 0; i < limit && !done(); ++i) {
            harness.step();
        }
        return done();
    }
    std::size_t count(const testing::ContainerId& id) {
        return gameplay_api::container_items(server(), id).size();
    }
    std::size_t count_on(std::size_t client, const testing::ContainerId& id) {
        return gameplay_api::container_items(harness.client_app(client).world(), id).size();
    }
    std::string notice_on(std::size_t client) {
        api::World& world = harness.client_app(client).world();
        const auto body = world.find_by_name(gameplay_api::player_entity_name({.value = harness.client(client).id()}));
        const auto* found = body ? world.try_get<const gameplay_api::ItemNotice>(*body) : nullptr;
        return found != nullptr ? found->text : std::string{};
    }
    std::string channel_notice_on(std::size_t client) {
        api::World& world = harness.client_app(client).world();
        const auto body = world.find_by_name(gameplay_api::player_entity_name({.value = harness.client(client).id()}));
        const auto* found = body ? world.try_get<const gameplay_api::ChannelNotice>(*body) : nullptr;
        return found != nullptr ? found->text : std::string{};
    }
    std::size_t in_record(const std::string& owner, const std::string& part) {
        const auto record = server().resource<engine_store::RecordStore>().read({.owner = owner, .part = part});
        EXPECT_TRUE(record.has_value());
        return record && record->has_value() ? (*record)->data["items"].size() : 0;
    }
};

class LootNetwork : public ::testing::TestWithParam<float> {};

TEST_P(LootNetwork, TwoPlayersOnOneGroundItemOneGetsItAndTheOtherIsRefused) {
    Session session(GetParam(), &safe_game);
    const auto heap = session.pile({sword()}, gameplay_api::LootLook::Drop);
    session.run(3);
    session.send(0, "loot.open");
    session.send(1, "loot.open");
    ASSERT_TRUE(session.until([&] { return session.count(loot_id("ada")) + session.count(loot_id("bob")) == 1; }));
    ASSERT_TRUE(session.until([&] { return session.notice_on(0) + session.notice_on(1) != ""; }));
    session.run(4);  // the winner's window reaches its client
    const std::size_t winner = session.count(loot_id("ada")) == 1 ? 0 : 1;
    const std::size_t loser = 1 - winner;
    ASSERT_EQ(session.count(loot_id(session.names[winner])), 1U);
    EXPECT_EQ(session.count(loot_id(session.names[loser])), 0U);
    EXPECT_EQ(session.count_on(winner, loot_id(session.names[winner])), 1U) << "the winner sees their window";
    EXPECT_EQ(session.count_on(loser, loot_id(session.names[winner])), 0U) << "nobody else sees inside";
    EXPECT_EQ(session.notice_on(loser), "someone else is looting that");

    const auto uid = gameplay_api::container_items(session.server(), loot_id(session.names[winner])).at(0).item.uid;
    // The loser cannot take it either.
    session.send(loser, "test.take " + std::to_string(uid.value));
    session.send(winner, "test.take " + std::to_string(uid.value));
    ASSERT_TRUE(session.until([&] { return session.count(bag_id(session.names[winner])) == 1U; }));
    session.run(6);  // the loser's refused line has arrived too
    EXPECT_EQ(session.count(bag_id(session.names[winner])), 1U);
    EXPECT_EQ(session.count(bag_id(session.names[loser])), 0U);
    EXPECT_EQ(session.count(loot_id(session.names[winner])), 0U);
    EXPECT_TRUE(session.server().get<gameplay_api::LootPileContents>(heap).items.empty());
}

TEST_P(LootNetwork, TwoPlayersChannelingOneChestOneGetsItAndTheOtherIsToldWhy) {
    Session session(GetParam(), &dangerous_game);
    session.pile({sword(), sword()}, gameplay_api::LootLook::Chest);
    session.run(3);
    session.send(0, "loot.open");
    session.send(1, "loot.open");
    ASSERT_TRUE(session.until([&] { return session.count(loot_id("ada")) + session.count(loot_id("bob")) == 2; }));
    ASSERT_TRUE(session.until([&] {
        const std::size_t other = session.count(loot_id("ada")) == 2 ? 1 : 0;
        return session.channel_notice_on(other) == "Cancelled: taken by someone" ||
               session.notice_on(other) == "someone else is looting that";
    }));
    const std::size_t winner = session.count(loot_id("ada")) == 2 ? 0 : 1;
    const std::size_t loser = 1 - winner;
    EXPECT_EQ(session.count(loot_id(session.names[winner])), 2U);
    EXPECT_EQ(session.count(loot_id(session.names[loser])), 0U);
    // The loser's channel was either cancelled when the winner's completed, or refused at the press.
    EXPECT_TRUE(session.channel_notice_on(loser) == "Cancelled: taken by someone" ||
                session.notice_on(loser) == "someone else is looting that")
        << session.channel_notice_on(loser) << " / " << session.notice_on(loser);
}

TEST_P(LootNetwork, ACorpseLootedByAPlayerWhoDisconnectsLosesAndDuplicatesNothing) {
    Session session(GetParam(), &safe_game);
    // A corpse: its two items already have uids and live in its own record.
    const engine_store::RecordKey key{.owner = "corpses/dev", .part = "c900"};
    const std::vector<gameplay_api::PlacedItem> placed{
        {.item = sword(900), .place = {.container = {}, .x = 0, .y = 0, .rotated = false}},
        {.item = sword(901), .place = {.container = {}, .x = 0, .y = 1, .rotated = false}}};
    engine_store::RecordBatch batch;
    batch.put(key, 1, gameplay_api::container_record(placed));
    ASSERT_TRUE(session.server().resource<engine_store::RecordStore>().write(batch).has_value());
    const auto heap = session.pile({sword(900), sword(901)}, gameplay_api::LootLook::Corpse);
    session.server().add<gameplay_api::LootPileRecord>(heap, gameplay_api::LootPileRecord{.key = key});
    session.run(3);
    session.send(0, "loot.open");
    ASSERT_TRUE(session.until([&] { return session.count(loot_id("ada")) == 2U; }));
    session.send(0, "test.take 900");
    ASSERT_TRUE(session.until([&] { return session.in_record("corpses/dev", "c900") == 1U; }));
    EXPECT_EQ(session.in_record("corpses/dev", "c900"), 1U);
    EXPECT_EQ(session.in_record("character/ada-1", "test_bag"), 1U);
    // Ada disconnects with the window open; her body leaves.
    session.harness.client(0).close(session.harness.client_app(0).world());
    session.server().add<api::RemoveNetEntity>(session.bodies[0]);
    ASSERT_TRUE(
        session.until([&] { return session.server().get<gameplay_api::LootPile>(heap).opened_by == std::nullopt; }));
    EXPECT_EQ(session.server().get<gameplay_api::LootPileContents>(heap).items.size(), 1U);
    EXPECT_EQ(session.in_record("corpses/dev", "c900"), 1U);
    // Bob takes the rest.
    session.send(1, "loot.open");
    ASSERT_TRUE(session.until([&] { return session.count(loot_id("bob")) == 1U; }));
    session.send(1, "test.take 901");
    ASSERT_TRUE(session.until([&] { return session.in_record("corpses/dev", "c900") == 0U; }));
    EXPECT_EQ(session.in_record("corpses/dev", "c900"), 0U);
    EXPECT_EQ(session.in_record("character/bob-1", "test_bag"), 1U);
    EXPECT_EQ(session.in_record("character/ada-1", "test_bag"), 1U);
}

TEST_P(LootNetwork, ADisconnectInTheMiddleOfAChannelLeavesThePileWhole) {
    Session session(GetParam(), &dangerous_game);
    const auto heap = session.pile({sword()}, gameplay_api::LootLook::Chest);
    session.run(3);
    session.send(0, "loot.open");
    ASSERT_TRUE(session.until([&] { return session.server().has<gameplay_api::Channel>(session.bodies[0]); }));
    session.harness.client(0).close(session.harness.client_app(0).world());
    session.server().add<api::RemoveNetEntity>(session.bodies[0]);
    session.run(40);  // longer than the channel
    EXPECT_EQ(session.server().get<gameplay_api::LootPile>(heap).opened_by, std::nullopt);
    EXPECT_EQ(session.server().get<gameplay_api::LootPileContents>(heap).items.size(), 1U);
    EXPECT_EQ(session.count(loot_id("ada")), 0U);
}

INSTANTIATE_TEST_SUITE_P(Links, LootNetwork, ::testing::Values(0.0F, 0.1F));

}  // namespace
}  // namespace retreat::modules_world_loot
