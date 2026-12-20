// The C++ rolls against the Rust ones: `migration/reference/item_rolls.json` holds the rarity picks, `between`,
// `roll_item`, `roll_random` and the `items.grant_test` draw order as the frozen Rust build produced them (dice are
// SimulationRng(seed).next_u64() % n). The rolls are the contract's, so this proves them for every module that rolls
// (item_rolls here; loot later). Native only: it reads the repository's files.
#include <gtest/gtest.h>

#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

#include "reference_golden.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/item_roll.hpp"
#include "retreat_gameplay_api/item_world.hpp"

namespace retreat::modules_item_rolls {
namespace {

using gameplay_api::Dice;
using Json = nlohmann::ordered_json;

// The entries of item_rolls.json a test reads (the file is big: a test builds only its own part).
Json golden(std::initializer_list<const char*> keys) {
    return golden::load_keys("item_rolls.json", keys);
}

// SimulationRng dice that remembers its draws as [n, result].
class Recording final : public Dice {
public:
    explicit Recording(std::uint64_t seed) : rng_(engine_api::SimulationRng::from_seed(seed)) {}
    std::uint64_t below(std::uint64_t n) override {
        const std::uint64_t value = gameplay_api::SimulationDice(rng_).below(n);
        draws.push_back(Json::array({n, value}));
        return value;
    }
    Json draws = Json::array();

private:
    engine_api::SimulationRng rng_;
};

// Always `roll % n`.
class One final : public Dice {
public:
    explicit One(std::uint64_t roll) : roll_(roll) {}
    std::uint64_t below(std::uint64_t n) override {
        return roll_ % n;
    }

private:
    std::uint64_t roll_;
};

gameplay_api::GridItemCatalog catalog_of(const Json& data) {
    gameplay_api::GridItemCatalog catalog;
    for (const Json& base : data.at("bases")) {
        gameplay_api::ItemBase made;
        made.id = base.at("id").get<std::string>();
        made.name = made.id;
        made.size =
            gameplay_api::UVec2{base.at("size")[0].get<std::uint32_t>(), base.at("size")[1].get<std::uint32_t>()};
        for (const Json& slot : base.at("slots")) {
            made.slots.push_back(*gameplay_api::equip_slot_from_index(slot.get<std::uint32_t>()));
        }
        made.two_handed = base.at("two_handed").get<bool>();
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

// The golden's item form: uid, base, rarity, affixes [[id, value]], level, quantity, size.
Json item_json(const gameplay_api::GridItem& item) {
    Json affixes = Json::array();
    for (const auto& affix : item.affixes) {
        affixes.push_back(Json::array({affix.affix, affix.value}));
    }
    Json out = Json::object();
    out["affixes"] = affixes;
    out["base"] = item.base;
    out["level"] = item.level_requirement;
    out["quantity"] = item.quantity;
    out["rarity"] = item.rarity;
    out["size"] = Json::array({item.size.x, item.size.y});
    out["uid"] = item.uid.value;
    return out;
}

// Both sides are compared as sorted-key JSON (nlohmann::json sorts), so the key order of the golden does not matter.
bool same(const Json& left, const Json& right) {
    return nlohmann::json::parse(left.dump()) == nlohmann::json::parse(right.dump());
}

// Each part of the file is a test of its own: the rarity picks and the number draws, then the item rolls, the random
// rolls and the test grants.
TEST(ItemRollsGolden, TheRarityPicksAndTheNumberDrawsAreReproduced) {
    const Json reference = golden({"catalog", "pick_rarity", "between"});
    const gameplay_api::GridItemCatalog catalog = catalog_of(reference.at("catalog"));

    std::uint32_t total_weight = 0;
    for (const auto& rarity : catalog.rarities) {
        total_weight += rarity.weight;
    }
    ASSERT_EQ(reference.at("pick_rarity").size(), total_weight);
    for (const Json& expected : reference.at("pick_rarity")) {
        One dice(expected.at("roll").get<std::uint64_t>());
        const gameplay_api::ItemRarity* picked = gameplay_api::pick_rarity(catalog.rarities, dice);
        ASSERT_NE(picked, nullptr);
        EXPECT_EQ(picked->id, expected.at("rarity").get<std::string>()) << "roll " << expected.at("roll");
    }

    ASSERT_EQ(reference.at("between").size(), 200U);
    for (const Json& expected : reference.at("between")) {
        Recording dice(expected.at("seed").get<std::uint64_t>());
        Json values = Json::array();
        for (int index = 0; index < 4; ++index) {
            values.push_back(gameplay_api::between(dice, expected.at("min").get<std::int64_t>(),
                                                   expected.at("max").get<std::int64_t>()));
        }
        EXPECT_EQ(values, expected.at("values")) << expected.dump();
    }
}

TEST(ItemRollsGolden, EveryItemRollIsReproduced) {
    const Json reference = golden({"catalog", "roll_item"});
    const gameplay_api::GridItemCatalog catalog = catalog_of(reference.at("catalog"));
    ASSERT_EQ(reference.at("roll_item").size(), 672U);
    for (const Json& expected : reference.at("roll_item")) {
        const gameplay_api::ItemBase* base = catalog.base(expected.at("base").get<std::string>());
        const gameplay_api::ItemRarity* rarity = catalog.rarity(expected.at("rarity").get<std::string>());
        ASSERT_TRUE(base != nullptr && rarity != nullptr);
        Recording dice(expected.at("seed").get<std::uint64_t>());
        const gameplay_api::GridItem item =
            gameplay_api::roll_item(catalog, *base, *rarity, expected.at("level").get<std::uint32_t>(), dice);
        EXPECT_EQ(dice.draws, expected.at("draws")) << expected.dump();
        EXPECT_TRUE(same(item_json(item), expected.at("item"))) << item_json(item).dump() << " vs " << expected.dump();
    }
}

TEST(ItemRollsGolden, EveryRandomRollIsReproduced) {
    const Json reference = golden({"catalog", "roll_random"});
    const gameplay_api::GridItemCatalog catalog = catalog_of(reference.at("catalog"));
    ASSERT_EQ(reference.at("roll_random").size(), 400U);
    for (const Json& expected : reference.at("roll_random")) {
        Recording dice(expected.at("seed").get<std::uint64_t>());
        const auto item = gameplay_api::roll_random(catalog, expected.at("level").get<std::uint32_t>(), dice);
        EXPECT_EQ(dice.draws.size(), expected.at("draws").get<std::size_t>()) << expected.dump();
        if (expected.at("item").is_null()) {
            EXPECT_FALSE(item.has_value());
        } else {
            if (!item.has_value()) {
                FAIL() << "item is empty";
            }
            EXPECT_TRUE(same(item_json(*item), expected.at("item"))) << expected.dump();
        }
    }
}

// items.grant_test <count>: level 1 + below(max level), then a random item, `count` times.
TEST(ItemRollsGolden, EveryTestGrantIsReproduced) {
    const Json reference = golden({"catalog", "grant_test"});
    const gameplay_api::GridItemCatalog catalog = catalog_of(reference.at("catalog"));
    ASSERT_EQ(reference.at("grant_test").size(), 60U);
    for (const Json& expected : reference.at("grant_test")) {
        Recording dice(expected.at("seed").get<std::uint64_t>());
        const auto max_level = expected.at("test_max_item_level").get<std::uint64_t>();
        Json items = Json::array();
        for (std::uint64_t index = 0; index < expected.at("count").get<std::uint64_t>(); ++index) {
            const auto level = static_cast<std::uint32_t>(1 + dice.below(max_level));
            const auto item = gameplay_api::roll_random(catalog, level, dice);
            if (!item.has_value()) {
                FAIL() << "item is empty";
            }
            items.push_back(item_json(*item));
        }
        EXPECT_TRUE(same(items, expected.at("items"))) << expected.dump();
    }
}

// The saved container and balance formats against `migration/reference/economy.json` (`container_records`,
// `record_keys`): the contract's `container_record` of rolled items, read back unchanged, and the keys and versions
// the town chest, the wallet and the display uids use. The modules that save (grid_inventory, equipment, town_chest,
// wallet, corpse_loot) all write through these.
TEST(EconomyGolden, SavedContainerAndBalanceFormatsMatchTheRustOnes) {
    const Json reference = golden::load_keys("economy.json", {"container_records", "record_keys"});
    const gameplay_api::GridItemCatalog catalog = catalog_of(golden({"catalog"}).at("catalog"));
    const gameplay_api::ContainerId bag{.value = "bag/ada-1"};

    const Json& records = reference.at("container_records");
    ASSERT_EQ(records.size(), 30U);
    for (std::uint64_t seed = 0; seed < records.size(); ++seed) {
        Recording dice(seed);
        std::vector<gameplay_api::PlacedItem> placed;
        for (std::uint32_t n = 0; n < seed % 5; ++n) {
            auto item = gameplay_api::roll_random(catalog, 7, dice);
            if (!item.has_value()) {
                FAIL() << "item is empty";
            }
            item->uid = gameplay_api::ItemUid{.value = 1000 + seed * 10 + n};
            placed.push_back(gameplay_api::PlacedItem{
                .item = *item, .place = {.container = bag, .x = n * 2, .y = 1, .rotated = n % 2 == 1}});
        }
        const Json& expected = records[seed];
        const engine_store::Json data = gameplay_api::container_record(placed);
        // The recorded text has sorted keys; compared as text, so 1 and 1.0 differ.
        EXPECT_EQ(nlohmann::json::parse(data.dump()).dump(), expected.at("record_text").get<std::string>())
            << "seed " << seed;
        const auto back = gameplay_api::items_from_record(data, bag);
        if (!back.has_value()) {
            FAIL() << back.error().message;
        }
        EXPECT_EQ(*back, placed) << "seed " << seed;
        ASSERT_EQ(expected.at("items").size(), placed.size());
        for (std::size_t index = 0; index < placed.size(); ++index) {
            const Json& row = expected.at("items")[index];
            const gameplay_api::PlacedItem& made = placed[index];
            EXPECT_EQ(row[0].get<std::uint64_t>(), made.item.uid.value);
            EXPECT_EQ(row[1].get<std::string>(), made.item.base);
            EXPECT_EQ(row[2].get<std::uint32_t>(), made.item.quantity);
            EXPECT_EQ(row[3].get<std::uint32_t>(), made.item.size.x);
            EXPECT_EQ(row[4].get<std::uint32_t>(), made.item.size.y);
            EXPECT_EQ(row[5].get<std::uint32_t>(), made.place.x);
            EXPECT_EQ(row[6].get<std::uint32_t>(), made.place.y);
            EXPECT_EQ(row[7].get<bool>(), made.place.rotated);
        }
    }

    const Json& keys = reference.at("record_keys");
    const gameplay_api::AccountId account{.value = "ada"};
    const engine_store::RecordKey balance = gameplay_api::balance_key(account);
    EXPECT_EQ(keys.at("balance")[0].get<std::string>(), balance.owner);
    EXPECT_EQ(keys.at("balance")[1].get<std::string>(), balance.part);
    EXPECT_EQ(keys.at("balance")[2].get<std::uint32_t>(), gameplay_api::balance_record_version);
    const engine_store::RecordKey chest = gameplay_api::town_chest_key(account);
    EXPECT_EQ(keys.at("town_chest")[0].get<std::string>(), chest.owner);
    EXPECT_EQ(keys.at("town_chest")[1].get<std::string>(), chest.part);
    EXPECT_EQ(keys.at("town_chest")[2].get<std::uint32_t>(), gameplay_api::container_record_version);
    EXPECT_EQ(keys.at("balance_record_42").get<std::string>(), gameplay_api::balance_record(42).dump());
    EXPECT_EQ(keys.at("display_uid_base").get<std::string>(), std::to_string(gameplay_api::display_uid_base));
}

}  // namespace
}  // namespace retreat::modules_item_rolls
