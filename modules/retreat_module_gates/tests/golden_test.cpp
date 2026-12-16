// The gate rules and dice against the Rust ones (`migration/reference/selection.json`: `gate_ranks`, `closed_slots`,
// `gate_spawns` for 30 configurations and seeds; `gate_rules` is its prose). Replays the Rust harness
// (migration/reference/dump_source/select.rs.txt, `gates`). Native only (it reads the repository's file).
#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "harness.hpp"
#include "retreat_coresdk_rng/rng.hpp"

namespace retreat::modules_gates {
namespace {

namespace api = engine_api;
using gameplay_api::GateRank;
using Json = nlohmann::ordered_json;

Json golden() {
    std::ifstream stream(RETREAT_MODULES_ROOT "/migration/reference/selection.json", std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

std::string letter(GateRank rank) {
    return std::string(gameplay_api::gate_rank_letter(rank));
}

GatesConfig gate_config(std::uint32_t slots, std::uint32_t spots, std::uint32_t misjudge) {
    GatesConfig config;
    for (std::uint32_t i = 0; i < slots; ++i) {
        config.slots.push_back(
            {.dungeon = {"d" + std::to_string(i)}, .rank = gameplay_api::all_gate_ranks.at((i / 2) % 6)});
    }
    for (std::uint32_t i = 0; i < spots; ++i) {
        config.spots.push_back({.name = "s" + std::to_string(i), .feet = {static_cast<float>(i), 0.0F, 0.0F}});
    }
    config.misjudge_one_in = misjudge;
    return config;
}

TEST(GatesGolden, RanksAndTextsMatchTheRustModule) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/selection.json is missing";
    const Json& ranks = reference.at("gate_ranks");
    ASSERT_EQ(ranks.size(), gameplay_api::all_gate_ranks.size());
    for (std::size_t i = 0; i < ranks.size(); ++i) {
        const GateRank rank = gameplay_api::all_gate_ranks.at(i);
        const Json& expected = ranks.at(i);
        EXPECT_EQ(letter(rank), expected.at("rank").get<std::string>());
        EXPECT_EQ(gameplay_api::gate_rank_index(rank), expected.at("index").get<std::size_t>());
        EXPECT_EQ(letter(shown_rank(rank, true)), expected.at("shown_when_misjudged").get<std::string>());
        EXPECT_EQ(rank_text(rank, false), expected.at("text").get<std::string>());
        EXPECT_EQ(rank_text(rank, true), expected.at("text_cleared").get<std::string>());
    }
}

TEST(GatesGolden, TheClosedSlotsMatchTheRustModule) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& expected = reference.at("closed_slots");
    const auto config = gate_config(expected.at("slots").get<std::uint32_t>(), 2, 10);
    std::vector<gameplay_api::AreaId> open;
    for (const auto& name : expected.at("open").get<std::vector<std::string>>()) {
        open.push_back({name});
    }
    std::vector<std::string> closed;
    for (const auto& area : closed_slots(config.slots, open)) {
        closed.push_back(area.value);
    }
    EXPECT_EQ(closed, expected.at("closed").get<std::vector<std::string>>());
}

TEST(GatesGolden, TheDiceOpenTheSameGatesAsTheRustModule) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded());
    const Json& cases = reference.at("gate_spawns");
    ASSERT_EQ(cases.size(), 30U);
    for (const Json& expected : cases) {
        const auto seed = expected.at("seed").get<std::uint64_t>();
        const auto slots = expected.at("slots").get<std::uint32_t>();
        const auto spots = expected.at("spots").get<std::uint32_t>();
        const auto misjudge = expected.at("misjudge_one_in").get<std::uint32_t>();
        const std::string label = "slots " + std::to_string(slots) + ", spots " + std::to_string(spots) +
                                  ", misjudge " + std::to_string(misjudge) + ", seed " + std::to_string(seed);
        api::App app;
        app.insert_resource(gate_config(slots, spots, misjudge));
        app.insert_resource(api::SimulationRng::from_seed(seed));
        install_gates(app);
        ASSERT_TRUE(app.finish().has_value());
        api::World& world = app.world();
        gameplay_api::MapAreas map;
        for (std::uint32_t i = 0; i < slots; ++i) {
            map.areas.push_back(
                testing::make_area("d" + std::to_string(i), 200.0F * static_cast<float>(i + 1), false, 1));
        }
        world.insert_resource(map);
        auto gen = coresdk_rng::RetreatRng::from_seed(seed + 7000);
        std::size_t op_index = 0;
        for (const Json& op : expected.at("ops")) {
            const std::string where = label + ", op " + std::to_string(op_index++);
            const auto open = open_gates(world);
            if (!open.empty() && gen.next_u64() % 3 == 0) {
                const auto& gate = open.at(static_cast<std::size_t>(gen.next_u64() % open.size()));
                ASSERT_EQ(op.at(0).get<std::string>(), "close") << where;
                EXPECT_EQ(gate.life.dungeon.value, op.at(1).get<std::string>()) << where;
                world.despawn(gate.entity);
                continue;
            }
            spawn_one(world);
            ASSERT_EQ(op.at(0).get<std::string>(), "spawn") << where;
            std::vector<OpenGate> fresh;
            for (const auto& gate : open_gates(world)) {
                if (std::ranges::none_of(open, [&](const OpenGate& before) { return before.entity == gate.entity; })) {
                    fresh.push_back(gate);
                }
            }
            if (op.at(1).is_null()) {
                EXPECT_TRUE(fresh.empty()) << where;
                continue;
            }
            ASSERT_EQ(fresh.size(), 1U) << where;
            const Json& spawned = op.at(1);
            const auto& life = fresh.front().life;
            EXPECT_EQ(life.dungeon.value, spawned.at("dungeon").get<std::string>()) << where;
            EXPECT_EQ(life.spot, spawned.at("spot").get<std::string>()) << where;
            EXPECT_EQ(letter(life.true_rank), spawned.at("true_rank").get<std::string>()) << where;
            EXPECT_EQ(letter(world.get<gameplay_api::EntryGate>(fresh.front().entity).shown_rank),
                      spawned.at("shown_rank").get<std::string>())
                << where;
            EXPECT_EQ(life.ticks_left, spawned.at("lifetime_ticks").get<std::uint32_t>()) << where;
        }
        EXPECT_EQ(std::to_string(world.resource<api::SimulationRng>().rng.next_u64()),
                  expected.at("next_u64_after").get<std::string>())
            << label;
    }
}

}  // namespace
}  // namespace retreat::modules_gates
