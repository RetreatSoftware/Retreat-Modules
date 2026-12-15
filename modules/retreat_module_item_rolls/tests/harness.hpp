// A minimal app for the item_rolls tests (port of the helpers in tests/item_rolls/main.rs): a character playing in
// player 0, a hand-made 4 x 2 bag in place of the bag module, and a catalog with a sword and gold.
#pragma once

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_item_rolls/module.hpp"

namespace retreat::modules_item_rolls::testing {

using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::PlacedItem;
using gameplay_api::PlayerId;

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.size = gameplay_api::UVec2{1, 2};
    sword.slots = {gameplay_api::EquipSlot::MainHand};
    sword.max_stack = 1;
    sword.rollable = true;
    sword.affix_pool = {"strength", "speed"};
    sword.color = {0.5F, 0.5F, 0.5F};
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = gameplay_api::UVec2{1, 1};
    gold.max_stack = 100;
    gold.rollable = false;
    gold.color = {0.9F, 0.8F, 0.2F};
    const auto rarity = [](const char* id, std::uint32_t weight, std::pair<std::uint32_t, std::uint32_t> affixes,
                           std::array<float, 3> color) {
        return gameplay_api::ItemRarity{.id = id, .name = id, .weight = weight, .affixes = affixes, .color = color};
    };
    const auto affix = [](const char* id) {
        return gameplay_api::ItemAffix{.id = id, .text = std::string("+{} ") + id, .min = 1, .max = 5, .per_level = 1};
    };
    gameplay_api::GridItemCatalog data;
    data.bases = {sword, gold};
    data.rarities = {rarity("common", 1, {0, 0}, {1.0F, 1.0F, 1.0F}), rarity("rare", 1, {2, 2}, {1.0F, 1.0F, 0.3F})};
    data.affixes = {affix("strength"), affix("speed")};
    return data;
}

[[nodiscard]] inline gameplay_api::PlayingCharacter character() {
    return gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}};
}

[[nodiscard]] inline ContainerId bag_id() {
    return gameplay_api::container_id(ContainerKind::Bag, character().id);
}

class Game {
public:
    // `store` carries the records of an earlier run (a restart); empty: new records.
    explicit Game(const ItemRollsConfig& config = {}, std::uint64_t seed = 1,
                  std::optional<engine_store::RecordStore> store = std::nullopt) {
        engine_api::World& world = app.world();
        world.insert_resource(store ? std::move(*store) : engine_store::RecordStore::in_memory());
        world.insert_resource(engine_api::SimulationRng::from_seed(seed));
        world.insert_resource(catalog());
        app.insert_resource(config);
        install_item_rolls(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
        const auto body = world.spawn_named("character_ada-1_1");
        world.add<PlayerId>(*body, PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(*body, character());
        world.add<engine_api::Transform>(*body, engine_api::Transform{});
        // Opened from its record, as the bag module does (a restart finds the saved bag).
        const auto opened = gameplay_api::open_container(
            world,
            gameplay_api::ItemContainer{.id = bag_id(),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(4, 2, 0),
                                        .character = character().id,
                                        .only_in_safe_area = false,
                                        .drop_command = "test_bag.put",
                                        .record_owner = "character/ada-1",
                                        .record_part = "test_bag"},
            PlayerId{.value = 0});
        EXPECT_TRUE(opened.has_value()) << (opened ? "" : opened.error().message);
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    [[nodiscard]] std::vector<PlacedItem> bag() {
        return gameplay_api::container_items(app.world(), bag_id());
    }
    // The current item notice of the character's body (serial 0 and no text before any).
    [[nodiscard]] gameplay_api::ItemNotice notice() {
        const auto body = app.world().find_by_name("character_ada-1_1");
        const auto* found = app.world().try_get<const gameplay_api::ItemNotice>(*body);
        return found != nullptr ? *found : gameplay_api::ItemNotice{};
    }
    // Runs a player request that must be refused and returns the notice the player got (a refusal is the player's
    // notice, not an error).
    [[nodiscard]] std::string refusal(const std::string& line) {
        const std::uint32_t before = notice().serial;
        ok(line);
        const gameplay_api::ItemNotice after = notice();
        EXPECT_GT(after.serial, before) << "`" << line << "` was not refused";
        return after.text;
    }

    engine_api::App app;
};

}  // namespace retreat::modules_item_rolls::testing
