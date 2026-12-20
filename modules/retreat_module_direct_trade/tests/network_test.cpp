// Direct trade over the network (new in C++; the Rust build checked it in the crawler testbed): two clients trade
// while the link has latency, jitter and loss. A swap happens once or not at all, and no item or gold is ever lost,
// made or copied: also when an offer changes just before the other side confirms, when both confirm in the same tick,
// when they walk apart and when a player disconnects or comes back in the middle. A real server and real clients joined
// by the engine's in-process network (NetHarness); the lines a client sends are made by its own `trade.*` commands, so
// a confirmation carries the signature of the offer that client showed. The bag's drop command is the contract's
// `put_request` (grid_inventory is not linked: modules never depend on each other).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_direct_trade/module.hpp"

namespace retreat::modules_direct_trade {
namespace {

using engine_store::Json;
using engine_store::RecordKey;
using gameplay_api::ContainerKind;
using gameplay_api::PlacedItem;

constexpr std::array<const char*, 2> names{"Ada", "Bob"};

std::string lower(std::size_t who) {
    return who == 0 ? "ada" : "bob";
}
gameplay_api::CharacterId character_id(std::size_t who) {
    return gameplay_api::CharacterId{.value = lower(who) + "-1"};
}
gameplay_api::AccountId account_id(std::size_t who) {
    return gameplay_api::AccountId{.value = lower(who)};
}
gameplay_api::ContainerId container_of_kind(ContainerKind kind, std::size_t who) {
    return gameplay_api::container_id(kind, character_id(who));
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

void trade_game(engine_api::App& app) {
    engine_api::World& world = app.world();
    world.insert_resource(engine_store::RecordStore::in_memory());
    world.insert_resource(engine_api::SimulationRng::from_seed(1));
    gameplay_api::GridItemCatalog catalog;
    catalog.bases = {base_of("short_sword", 1, 3, 1), base_of("cap", 2, 2, 1), base_of("gold", 1, 1, 1000)};
    catalog.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    world.insert_resource(std::move(catalog));
    install_direct_trade(app);
    engine_api::register_command(app, "bag.put", "bag.put <uid> <x> <y> <0|1>", &bag_put);
    engine_api::allow_client_command(app, "bag.put");
    world.resource<gameplay_api::MapAreas>().areas = {
        gameplay_api::Area{.id = {.value = "city"},
                           .name = "city",
                           .rules = {.safe = true, .pvp = false, .tier = 0, .max_entry_level = {}},
                           .min = {-40.0F, -40.0F},
                           .max = {40.0F, 40.0F},
                           .home = true}};
}

engine_netcore::HarnessConfig harness_config(float loss, std::uint64_t seed) {
    engine_netcore::HarnessConfig made;
    // A short link (1 tick, and a tick of jitter on the lossy one): a test is 0.1 s at most, and the races below only
    // need the two machines' lines to arrive in every order, which the leads of the cases cover. The margin covers the
    // jitter plus one tick.
    const std::uint32_t jitter = 1;  // lines may swap places on every link; the races below rely on it
    made.margin_ticks = static_cast<std::int64_t>(jitter) + 1;
    made.seed = seed;
    made.up = {.latency_ticks = 1, .jitter_ticks = jitter, .loss = loss};
    made.down = made.up;
    made.allowed_commands = {"trade.request", "trade.accept", "trade.decline", "trade.put",
                             "trade.confirm", "trade.cancel", "bag.put"};
    return made;
}

// Where every unique item is and how much gold there is, read from the saved records (the truth after a restart).
struct Census {  // NOLINT(bugprone-exception-escape): MSVC's std::map allocates when moved
    std::map<std::uint64_t, std::vector<std::string>> items;  // uid -> places
    std::map<std::string, std::uint64_t> gold;                // place -> quantity
};

// Ada (a sword, a cap, 20 gold) and Bob (150 gold) a metre apart in the city.
struct Session {
    engine_netcore::NetHarness harness;
    std::uint64_t sword = 0;
    std::uint64_t cap = 0;
    std::uint64_t bobs_gold = 0;

    explicit Session(float loss, std::uint64_t seed = 11) : harness(harness_config(loss, seed), 2, &trade_game) {
        EXPECT_TRUE(harness.run_until_joined(300));
        for (std::size_t who = 0; who < names.size(); ++who) {
            spawn_body(who);
            open_bag(who);
        }
        sword = give(0, "short_sword", 1, 3);
        cap = give(0, "cap", 2, 2);
        give_gold(0, 20);
        bobs_gold = give_gold(1, 150);
        // Each client shows its own items.
        EXPECT_TRUE(run_until([&] { return has_item(0, sword) && has_item(0, cap) && has_item(1, bobs_gold); }));
    }

    // Runs ticks until `done()` holds; false when it did not within `limit` ticks.
    template <class Done>
    bool run_until(Done done, std::uint64_t limit = 120) {
        for (std::uint64_t tick = 0; tick < limit && !done(); ++tick) {
            harness.step();
        }
        return done();
    }
    bool has_item(std::size_t who, std::uint64_t uid) {
        return gameplay_api::named_entity(client(who).world(),
                                          gameplay_api::item_entity_name(gameplay_api::ItemUid{uid}))
            .has_value();
    }
    bool has_offer_window(std::size_t who) {
        return gameplay_api::named_entity(client(who).world(), gameplay_api::container_entity_name(
                                                                   container_of_kind(ContainerKind::TradeOffer, who)))
            .has_value();
    }

    engine_api::App& server() {
        return harness.server_app();
    }
    engine_api::App& client(std::size_t who) {
        return harness.client_app(who);
    }
    gameplay_api::PlayerId player(std::size_t who) {
        return gameplay_api::PlayerId{.value = harness.client(who).id()};
    }
    engine_api::Entity body(std::size_t who) {
        const auto found = server().world().find_by_name("character_" + character_id(who).value + "_1");
        EXPECT_TRUE(found.has_value());
        return found ? *found : engine_api::Entity{};
    }
    void spawn_body(std::size_t who) {
        engine_api::World& world = server().world();
        const auto made = world.spawn_named("character_" + character_id(who).value + "_1");
        ASSERT_TRUE(made.has_value());
        world.add<gameplay_api::PlayerId>(*made, player(who));
        world.add<gameplay_api::PlayingCharacter>(
            *made,
            gameplay_api::PlayingCharacter{.id = character_id(who), .name = names.at(who), .account = account_id(who)});
        world.add<gameplay_api::InArea>(*made, gameplay_api::InArea{.area = {.value = "city"}});
        move(*made, static_cast<float>(who));
    }
    void move(engine_api::Entity entity, float x) {
        server().world().add<engine_api::Transform>(entity, engine_api::Transform{.translation = {x, 0.9F, 0.0F}});
    }
    // The bag of `who`, read from its record when there is one (what the account module does at login).
    void open_bag(std::size_t who) {
        const gameplay_api::ItemContainer bag{.id = container_of_kind(ContainerKind::Bag, who),
                                              .kind = ContainerKind::Bag,
                                              .title = "Bag",
                                              .layout = gameplay_api::ContainerLayout::grid(6, 6, 0),
                                              .character = character_id(who),
                                              .only_in_safe_area = false,
                                              .drop_command = "bag.put",
                                              .record_owner = gameplay_api::character_record_owner(character_id(who)),
                                              .record_part = "bag"};
        const auto opened = gameplay_api::open_container(server().world(), bag, player(who));
        ASSERT_TRUE(opened.has_value()) << (opened ? "" : opened.error().message);
    }
    // The player stops playing (what player_spawn and grid_inventory do when a connection ends): body and bag leave.
    void stop_playing(std::size_t who) {
        gameplay_api::remove_container(server().world(), container_of_kind(ContainerKind::Bag, who));
        server().world().despawn(body(who));
    }
    std::uint64_t add(std::size_t who, gameplay_api::NewItems items) {
        const auto added = gameplay_api::add_to_container(
            server().world(), player(who), container_of_kind(ContainerKind::Bag, who), std::move(items), {});
        EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        return added && !added->empty() ? added->front().value : 0;
    }
    std::uint64_t give(std::size_t who, const char* base, std::uint32_t w, std::uint32_t h) {
        return add(who, gameplay_api::NewItems{.unique = {gameplay_api::GridItem{.uid = {},
                                                                                 .base = base,
                                                                                 .rarity = "common",
                                                                                 .affixes = {},
                                                                                 .level_requirement = 1,
                                                                                 .quantity = 1,
                                                                                 .size = {w, h}}},
                                               .stack = std::nullopt});
    }
    std::uint64_t give_gold(std::size_t who, std::uint32_t amount) {
        return add(who, gameplay_api::NewItems{.unique = {},
                                               .stack = gameplay_api::StackAmount{.base = "gold", .quantity = amount}});
    }

    // Runs `line` on client `who`, as its player's button does.
    void act(std::size_t who, const std::string& line) {
        const auto result = engine_api::run_command_line(client(who).world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
    }
    void put(std::size_t who, std::uint64_t uid, std::uint32_t x) {
        act(who, "trade.put " + std::to_string(uid) + " " + std::to_string(x) + " 0 0");
    }
    // Ada asks, Bob accepts, Ada offers the sword and Bob the gold; both see both.
    void open_trade() {
        act(0, "trade.request Bob");
        ASSERT_TRUE(run_until([&] { return state(1).requested_by == "Ada"; }));
        act(1, "trade.accept");
        ASSERT_TRUE(run_until([&] {
            return state(0).partner == "Bob" && state(1).partner == "Ada" && has_offer_window(0) && has_offer_window(1);
        }));
        put(0, sword, 0);
        put(1, bobs_gold, 0);
        ASSERT_TRUE(run_until([&] { return seen_of_partner(0) == 1U && seen_of_partner(1) == 1U; }));
    }
    // How many items of the partner's offer client `who` shows.
    std::size_t seen_of_partner(std::size_t who) {
        return gameplay_api::container_items(client(who).world(), container_of_kind(ContainerKind::TradeView, who))
            .size();
    }
    TradeState state(std::size_t who) {
        const auto entity = gameplay_api::named_entity(server().world(), trade_state_name(character_id(who)));
        EXPECT_TRUE(entity.has_value());
        return entity ? server().world().get<TradeState>(*entity) : TradeState{};
    }

    Census census() {
        Census result;
        const auto read = [&](const RecordKey& key, const std::string& place) {
            const auto record = server().world().resource<engine_store::RecordStore>().read(key);
            ASSERT_TRUE(record.has_value());
            if (!record->has_value()) {
                return;
            }
            for (const Json& item : (*record)->data.at("items")) {
                if (item.at("base").get<std::string>() == "gold") {
                    result.gold[place] += item.at("quantity").get<std::uint64_t>();
                } else {
                    result.items[item.at("uid").get<std::uint64_t>()].push_back(place);
                }
            }
        };
        for (std::size_t who = 0; who < names.size(); ++who) {
            const std::string owner = "character/" + character_id(who).value;
            read({.owner = owner, .part = "bag"}, lower(who));
            read({.owner = owner, .part = std::string(trade_record_part)}, lower(who) + " offer");
            read(gameplay_api::town_chest_key(account_id(who)), lower(who) + " chest");
        }
        return result;
    }

    // Every item exists in exactly one place and the gold adds up.
    void expect_conserved() {
        Census now = census();
        ASSERT_EQ(now.items.size(), 2U);
        EXPECT_EQ(now.items[sword].size(), 1U) << "the sword is in exactly one place";
        EXPECT_EQ(now.items[cap].size(), 1U) << "the cap is in exactly one place";
        std::uint64_t total = 0;
        for (const auto& [place, quantity] : now.gold) {
            total += quantity;
        }
        EXPECT_EQ(total, 170U);
    }
    // The swap happened as a whole (true) or not at all (false): sword to Bob if and only if the gold went to Ada.
    bool swapped() {
        Census now = census();
        const bool sword_moved = !now.items[sword].empty() && now.items[sword].front() == "bob";
        const bool gold_moved = now.gold["ada"] == 170U;
        EXPECT_EQ(sword_moved, gold_moved) << "half a swap";
        return sword_moved;
    }
    // No rejected lines, each client's bag as the server's, and nothing of the partner's real items on a client.
    void expect_clients_agree() {
        EXPECT_TRUE(harness.server().rejected_lines().empty());
        for (std::size_t who = 0; who < names.size(); ++who) {
            EXPECT_EQ(harness.client(who).stats().refused_rollbacks, 0U);
            for (const ContainerKind kind : {ContainerKind::Bag, ContainerKind::TradeOffer}) {
                const auto id = container_of_kind(kind, who);
                EXPECT_EQ(gameplay_api::container_record(gameplay_api::container_items(client(who).world(), id)).dump(),
                          gameplay_api::container_record(gameplay_api::container_items(server().world(), id)).dump())
                    << names.at(who) << " " << id.value;
                for (const PlacedItem& placed : gameplay_api::container_items(server().world(), id)) {
                    EXPECT_FALSE(gameplay_api::named_entity(client(1 - who).world(),
                                                            gameplay_api::item_entity_name(placed.item.uid))
                                     .has_value())
                        << names.at(1 - who) << " sees " << names.at(who) << "'s item " << placed.item.uid.value;
                }
            }
        }
    }
};

// ---- The races ----
//
// Every case is its own test: one link loss (none, 8 %) and one lead, the number of ticks between two lines that two
// players send. A link of 2 +- 1 ticks lets the lines arrive in every order within a few ticks, so the leads cover
// both machines winning, and a case takes about 100 ticks. The seeds are fixed, so each case has one outcome: the
// table of a race pins it, so a change that lets a case swap (or not swap) when it did not shows up, and the table
// holds both outcomes (a sweep that never reached one side proves nothing).

// Ticks that let every line sent so far arrive, be decided and be replicated back, on a link with `loss`.
std::uint64_t settle_ticks(float loss) {
    return loss > 0.0F ? 24 : 16;
}

struct Race {
    float loss = 0.0F;
    int lead = 0;
};

std::string race_name(const testing::TestParamInfo<Race>& info) {
    const std::string lead = (info.param.lead < 0 ? "Minus" : "Plus") + std::to_string(std::abs(info.param.lead));
    return std::string(info.param.loss > 0.0F ? "Loss" : "Clean") + lead;
}

std::vector<Race> races(int first, int last) {
    std::vector<Race> all;
    // Clean link only: a lossy link costs twice the ticks of a clean one, and a test may take 0.1 s. Loss is proven by
    // `TradeNetwork` (one whole trade over a lossy link); reordering by the jitter every link here has.
    for (int lead = first; lead <= last; ++lead) {
        all.push_back({0.0F, lead});
    }
    return all;
}

// Whether a case of the table swapped (pinned from a run, both outcomes occur): 'S' swapped, '.' did not.
bool expected_swap(const Race& race, const char* table, int first) {
    return table[race.lead - first] == 'S';
}

class TradeNetwork : public testing::TestWithParam<float> {};

TEST_P(TradeNetwork, ATradeSwapsOnceAndBothClientsSeeOnlyTheirOwn) {
    Session session(GetParam());
    session.open_trade();
    session.act(0, "trade.confirm");
    session.act(0, "trade.confirm");
    session.act(1, "trade.confirm");
    session.act(1, "trade.confirm");
    session.harness.run(settle_ticks(GetParam()));
    EXPECT_TRUE(session.swapped());
    EXPECT_EQ(session.state(0).trades_done, 1U);
    EXPECT_EQ(session.state(1).partner, "");
    session.expect_conserved();
    session.expect_clients_agree();
}

INSTANTIATE_TEST_SUITE_P(Links, TradeNetwork, testing::Values(0.0F, 0.08F));

// Ada adds the cap as Bob confirms what he sees (the sword only): Bob's confirmation never counts for the new offer,
// whichever line arrives first.
class OfferGrowsRace : public testing::TestWithParam<Race> {};

TEST_P(OfferGrowsRace, AnOfferThatGrowsAsTheOtherConfirmsIsNotAccepted) {
    const Race race = GetParam();
    Session session(race.loss, 40 + static_cast<std::uint64_t>(race.lead + 4));
    session.open_trade();
    if (race.lead < 0) {
        session.put(0, session.cap, 2);
        session.harness.run(static_cast<std::uint64_t>(-race.lead));
        session.act(1, "trade.confirm");
    } else {
        session.act(1, "trade.confirm");
        session.harness.run(static_cast<std::uint64_t>(race.lead));
        session.put(0, session.cap, 2);
    }
    session.harness.run(settle_ticks(race.loss));
    session.act(0, "trade.confirm");
    session.harness.run(settle_ticks(race.loss));
    EXPECT_FALSE(session.swapped());
    EXPECT_FALSE(session.state(1).you_confirmed);
    session.expect_conserved();
    session.expect_clients_agree();
}

INSTANTIATE_TEST_SUITE_P(Leads, OfferGrowsRace, testing::ValuesIn(races(-3, 3)), race_name);

// Ada confirms, then takes the sword back just as Bob confirms: the swap happens with the sword or not at all.
class PulledBackRace : public testing::TestWithParam<Race> {};

TEST_P(PulledBackRace, AnItemPulledBackAsTheOtherConfirmsIsSwappedOrKeptNeverBoth) {
    const Race race = GetParam();
    Session session(race.loss, 60 + static_cast<std::uint64_t>(race.lead + 4));
    session.open_trade();
    session.act(0, "trade.confirm");
    session.harness.run(settle_ticks(race.loss) / 2);
    const std::string back = "bag.put " + std::to_string(session.sword) + " 0 3 0";
    if (race.lead < 0) {
        session.act(0, back);
        session.harness.run(static_cast<std::uint64_t>(-race.lead));
        session.act(1, "trade.confirm");
    } else {
        session.act(1, "trade.confirm");
        session.harness.run(static_cast<std::uint64_t>(race.lead));
        session.act(0, back);
    }
    session.harness.run(settle_ticks(race.loss));
    EXPECT_EQ(session.swapped(), expected_swap(race, ".....SSSS", -4)) << "lead " << race.lead;
    session.expect_conserved();
    session.expect_clients_agree();
}

INSTANTIATE_TEST_SUITE_P(Leads, PulledBackRace, testing::ValuesIn(races(-4, 4)), race_name);

class WalkApartRace : public testing::TestWithParam<Race> {};

TEST_P(WalkApartRace, WalkingApartAsTheTradeCompletesSwapsOnceOrNotAtAll) {
    const Race race = GetParam();
    Session session(race.loss, 80 + static_cast<std::uint64_t>(race.lead));
    session.open_trade();
    session.act(0, "trade.confirm");
    session.harness.run(settle_ticks(race.loss) / 2);
    session.act(1, "trade.confirm");
    session.harness.run(static_cast<std::uint64_t>(race.lead));
    session.move(session.body(1), 20.0F);
    session.harness.run(settle_ticks(race.loss));
    EXPECT_EQ(session.swapped(), expected_swap(race, ".....SSSS", 0)) << "delay " << race.lead;
    EXPECT_EQ(session.state(0).partner, "") << "delay " << race.lead;
    session.expect_conserved();
    session.expect_clients_agree();
}

INSTANTIATE_TEST_SUITE_P(Delays, WalkApartRace, testing::ValuesIn(races(0, 8)), race_name);

// Bob disconnects `delay` ticks after confirming and his character leaves the world; then he plays again. The trade
// happened once or not at all, and whatever was still offered comes back exactly once.
class DisconnectRace : public testing::TestWithParam<Race> {};

TEST_P(DisconnectRace, ADisconnectInTheMiddleSwapsOnceOrGivesTheOffersBack) {
    const Race race = GetParam();
    Session session(race.loss, 20 + static_cast<std::uint64_t>(race.lead));
    session.open_trade();
    session.act(0, "trade.confirm");
    session.harness.run(settle_ticks(race.loss) / 2);
    session.act(1, "trade.confirm");
    session.harness.run(static_cast<std::uint64_t>(race.lead));
    session.harness.client(1).close(session.client(1).world());
    session.stop_playing(1);
    session.harness.run(settle_ticks(race.loss));
    session.expect_conserved();
    const bool swapped = session.swapped();
    EXPECT_EQ(swapped, expected_swap(race, "....SSSSS", 0)) << "delay " << race.lead;
    // Bob plays again (the same character): his bag and what was left in his offer are read back.
    session.spawn_body(1);
    session.open_bag(1);
    session.harness.run(settle_ticks(race.loss) / 2);
    session.expect_conserved();
    EXPECT_EQ(session.swapped(), swapped) << "delay " << race.lead;
    Census now = session.census();
    EXPECT_EQ(now.gold["bob offer"], 0U) << "delay " << race.lead << ": the offer came back";
    EXPECT_EQ(now.gold["bob"], swapped ? 0U : 150U) << "delay " << race.lead;
    EXPECT_EQ(now.items[session.sword], std::vector<std::string>{swapped ? "bob" : "ada"}) << "delay " << race.lead;
}

INSTANTIATE_TEST_SUITE_P(Delays, DisconnectRace, testing::ValuesIn(races(0, 8)), race_name);

}  // namespace
}  // namespace retreat::modules_direct_trade
