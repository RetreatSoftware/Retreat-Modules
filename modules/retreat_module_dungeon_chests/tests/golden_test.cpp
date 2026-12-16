// The C++ loot rolls against the Rust ones: every entry of `migration/reference/loot.json` (catalog, gold_base, tables,
// roll_loot, shared_rng, monster_drops). The rolls are the contract's `roll_loot`; chests draw them from one shared
// SimulationRng, monster drops from a derived stream. Runs on every preset: the wasm test embeds the file (CMakeLists),
// so native and web are proven to roll the same bits.
#include <gtest/gtest.h>

#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_gameplay_api/item_roll.hpp"
#include "retreat_gameplay_api/loot.hpp"

namespace retreat::modules_dungeon_chests {
namespace {

using Json = nlohmann::json;

Json golden() {
    std::ifstream stream(RETREAT_LOOT_GOLDEN, std::ios::binary);
    return Json::parse(stream, nullptr, false);
}

gameplay_api::GridItemCatalog catalog_of(const Json& data) {
    gameplay_api::GridItemCatalog catalog;
    for (const Json& base : data.at("bases")) {
        gameplay_api::ItemBase made;
        made.id = base.at("id").get<std::string>();
        made.name = made.id;
        made.size =
            gameplay_api::UVec2{base.at("size")[0].get<std::uint32_t>(), base.at("size")[1].get<std::uint32_t>()};
        made.max_stack = base.at("max_stack").get<std::uint32_t>();
        made.rollable = base.at("rollable").get<bool>();
        made.affix_pool = base.at("affix_pool").get<std::vector<std::string>>();
        catalog.bases.push_back(std::move(made));
    }
    for (const Json& rarity : data.at("rarities")) {
        catalog.rarities.push_back(gameplay_api::ItemRarity{
            .id = rarity.at("id").get<std::string>(),
            .name = rarity.at("id").get<std::string>(),
            .weight = rarity.at("weight").get<std::uint32_t>(),
            .affixes = {rarity.at("affixes")[0].get<std::uint32_t>(), rarity.at("affixes")[1].get<std::uint32_t>()},
            .color = {1.0F, 1.0F, 1.0F}});
    }
    for (const Json& affix : data.at("affixes")) {
        catalog.affixes.push_back(gameplay_api::ItemAffix{.id = affix.at("id").get<std::string>(),
                                                          .text = "+{} " + affix.at("id").get<std::string>(),
                                                          .min = affix.at("min").get<std::int32_t>(),
                                                          .max = affix.at("max").get<std::int32_t>(),
                                                          .per_level = affix.at("per_level").get<std::int32_t>()});
    }
    return catalog;
}

gameplay_api::LootTables tables_of(const Json& reference) {
    gameplay_api::LootTables tables;
    tables.gold_base = reference.at("gold_base").get<std::string>();
    for (const Json& table : reference.at("tables")) {
        tables.tables.push_back(gameplay_api::LootTable{
            .id = table.at("id").get<std::string>(),
            .items = {table.at("items")[0].get<std::uint32_t>(), table.at("items")[1].get<std::uint32_t>()},
            .gold = {table.at("gold")[0].get<std::uint32_t>(), table.at("gold")[1].get<std::uint32_t>()},
            .bases = table.at("bases").get<std::vector<std::string>>()});
    }
    return tables;
}

Json items_json(const std::vector<gameplay_api::GridItem>& items) {
    Json out = Json::array();
    for (const gameplay_api::GridItem& item : items) {
        Json affixes = Json::array();
        for (const auto& affix : item.affixes) {
            affixes.push_back(Json::array({affix.affix, affix.value}));
        }
        out.push_back({{"affixes", affixes},
                       {"base", item.base},
                       {"level", item.level_requirement},
                       {"quantity", item.quantity},
                       {"rarity", item.rarity},
                       {"size", Json::array({item.size.x, item.size.y})},
                       {"uid", item.uid.value}});
    }
    return out;
}

// Counts the draws, so a roll that draws more or less than Rust fails even when the items happen to agree.
class Counting final : public gameplay_api::Dice {
public:
    explicit Counting(engine_api::SimulationRng& rng) : rng_(&rng) {}
    std::uint64_t below(std::uint64_t n) override {
        ++draws;
        return gameplay_api::SimulationDice(*rng_).below(n);
    }
    std::size_t draws = 0;

private:
    engine_api::SimulationRng* rng_;
};

TEST(LootGolden, EveryTableRollIsReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/loot.json cannot be read";
    const auto catalog = catalog_of(reference.at("catalog"));
    const auto tables = tables_of(reference);
    ASSERT_FALSE(reference.at("roll_loot").empty());
    for (const Json& expected : reference.at("roll_loot")) {
        const auto* table = tables.table(expected.at("table").get<std::string>());
        ASSERT_NE(table, nullptr);
        auto rng = engine_api::SimulationRng::from_seed(expected.at("seed").get<std::uint64_t>());
        Counting dice(rng);
        const auto items = gameplay_api::roll_loot(catalog, tables, *table, expected.at("level"), dice);
        EXPECT_EQ(items_json(items), expected.at("items")) << expected.dump();
        EXPECT_EQ(dice.draws, expected.at("draws").get<std::size_t>()) << expected.dump();
    }
}

TEST(LootGolden, ChestFillsFromOneSharedGeneratorAreReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/loot.json cannot be read";
    const auto catalog = catalog_of(reference.at("catalog"));
    const auto tables = tables_of(reference);
    std::map<std::uint64_t, engine_api::SimulationRng> generators;
    ASSERT_FALSE(reference.at("shared_rng").empty());
    for (const Json& expected : reference.at("shared_rng")) {
        const auto seed = expected.at("seed").get<std::uint64_t>();
        auto& rng = generators.try_emplace(seed, engine_api::SimulationRng::from_seed(seed)).first->second;
        gameplay_api::SimulationDice dice(rng);
        const auto* table = tables.table(expected.at("table").get<std::string>());
        ASSERT_NE(table, nullptr);
        const auto items = gameplay_api::roll_loot(catalog, tables, *table, expected.at("level"), dice);
        EXPECT_EQ(items_json(items), expected.at("items")) << expected.dump();
    }
}

TEST(LootGolden, MonsterDropStreamsAreReproduced) {
    const Json reference = golden();
    ASSERT_FALSE(reference.is_discarded()) << "migration/reference/loot.json cannot be read";
    const auto catalog = catalog_of(reference.at("catalog"));
    const auto tables = tables_of(reference);
    ASSERT_FALSE(reference.at("monster_drops").empty());
    for (const Json& expected : reference.at("monster_drops")) {
        const engine_api::SimulationSeed seed{.value = expected.at("seed").get<std::uint64_t>()};
        const auto stream = expected.at("stream").get<std::string>();
        const auto key = expected.at("key").get<std::string>();
        auto probe = engine_api::SimulationRng{.rng = seed.stream(stream, key)};
        for (const Json& first : expected.at("first_u64")) {
            EXPECT_EQ(std::to_string(probe.rng.next_u64()), first.get<std::string>()) << key;
        }
        auto rng = engine_api::SimulationRng{.rng = seed.stream(stream, key)};
        gameplay_api::SimulationDice dice(rng);
        const auto* table = tables.table(expected.at("table").get<std::string>());
        ASSERT_NE(table, nullptr);
        const auto items = gameplay_api::roll_loot(catalog, tables, *table, expected.at("level"), dice);
        EXPECT_EQ(items_json(items), expected.at("items")) << expected.dump();
    }
}

}  // namespace
}  // namespace retreat::modules_dungeon_chests
