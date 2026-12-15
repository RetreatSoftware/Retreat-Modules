// A minimal app for the grid_inventory tests (port of the helpers in tests/grid_inventory/main.rs): a character
// playing in player 0, a 4 x 3 bag and a catalog with a sword, a shield and gold.
#pragma once

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_grid_inventory/module.hpp"

namespace retreat::modules_grid_inventory::testing {

using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlacedItem;
using gameplay_api::PlayerId;

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    const auto base = [](const char* id, std::uint32_t w, std::uint32_t h, std::uint32_t max_stack) {
        gameplay_api::ItemBase made;
        made.id = id;
        made.name = id;
        made.size = gameplay_api::UVec2{w, h};
        made.max_stack = max_stack;
        made.rollable = true;
        made.color = {0.5F, 0.5F, 0.5F};
        return made;
    };
    gameplay_api::GridItemCatalog data;
    data.bases = {base("sword", 1, 3, 1), base("shield", 2, 2, 1), base("gold", 1, 1, 100)};
    data.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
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
    Game() {
        engine_api::World& world = app.world();
        world.insert_resource(engine_store::RecordStore::in_memory());
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        app.insert_resource(GridInventoryConfig{.columns = 4, .rows = 3});
        install_grid_inventory(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    }

    engine_api::Entity spawn_body() {
        engine_api::World& world = app.world();
        const auto body = world.spawn_named("character_ada-1_1");
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(*body, character());
        world.add<engine_api::Transform>(*body, engine_api::Transform{});
        return *body;
    }

    void tick() {
        app.run_fixed_tick();
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    // Puts `unique` bases (one each) and `gold` gold into the bag, as the item modules do.
    std::vector<ItemUid> give(const std::vector<std::string>& unique, std::uint32_t gold) {
        const gameplay_api::GridItemCatalog items = catalog();
        gameplay_api::NewItems added;
        for (const std::string& base : unique) {
            added.unique.push_back(gameplay_api::GridItem{.uid = {},
                                                          .base = base,
                                                          .rarity = "common",
                                                          .affixes = {},
                                                          .level_requirement = 1,
                                                          .quantity = 1,
                                                          .size = items.base(base)->size});
        }
        if (gold > 0) {
            added.stack = gameplay_api::StackAmount{.base = "gold", .quantity = gold};
        }
        const auto uids =
            gameplay_api::add_to_container(app.world(), PlayerId{.value = 0}, bag_id(), std::move(added), {});
        EXPECT_TRUE(uids.has_value()) << (uids ? "" : uids.error().message);
        return uids.value_or(std::vector<ItemUid>{});
    }

    [[nodiscard]] std::vector<PlacedItem> bag() {
        return gameplay_api::container_items(app.world(), bag_id());
    }

    // The engine retires removed entities; without it, despawn them.
    void despawn_removed() {
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }

    [[nodiscard]] gameplay_api::ItemNotice notice() {
        const auto body = app.world().find_by_name("character_ada-1_1");
        const auto* found = body ? app.world().try_get<const gameplay_api::ItemNotice>(*body) : nullptr;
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

}  // namespace retreat::modules_grid_inventory::testing
