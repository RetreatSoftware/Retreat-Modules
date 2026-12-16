// A minimal world server for the world loot tests (port of the helpers in tests/world_loot/main.rs): characters with a
// 6 x 6 bag, one area (safe or not) and piles of swords.
#pragma once

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/interaction.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_world_loot/module.hpp"

namespace retreat::modules_world_loot::testing {

namespace api = engine_api;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.size = gameplay_api::UVec2{1, 3};
    sword.max_stack = 1;
    sword.rollable = true;
    gameplay_api::GridItemCatalog data;
    data.bases = {sword};
    data.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    return data;
}

[[nodiscard]] inline gameplay_api::GridItem sword(std::uint64_t uid = 0) {
    return {.uid = {uid},
            .base = "sword",
            .rarity = "common",
            .affixes = {},
            .level_requirement = 1,
            .quantity = 1,
            .size = {1, 3}};
}

[[nodiscard]] inline gameplay_api::PlayingCharacter character(const std::string& name) {
    return {.id = {name + "-1"}, .name = name, .account = {name}};
}

// One area around everything, safe or not.
[[nodiscard]] inline gameplay_api::MapAreas areas(bool safe) {
    return {.areas = {{.id = {"world"},
                       .name = "World",
                       .rules = {.safe = safe, .pvp = !safe, .tier = safe ? 0U : 1U, .max_entry_level = std::nullopt},
                       .min = {-1000.0F, -1000.0F},
                       .max = {1000.0F, 1000.0F},
                       .home = safe}}};
}

[[nodiscard]] inline ContainerId bag_id(const std::string& name) {
    return gameplay_api::container_id(ContainerKind::Bag, character(name).id);
}
[[nodiscard]] inline ContainerId loot_id(const std::string& name) {
    return gameplay_api::container_id(ContainerKind::Loot, character(name).id);
}

// A body called `body_name` of character `name`, played by `player`, standing at `x`, with an empty 6 x 6 bag.
inline api::Entity spawn_body(api::World& world, const std::string& body_name, const std::string& name, PlayerId player,
                              float x) {
    const auto made = world.spawn_named(body_name);
    EXPECT_TRUE(made.has_value());
    const api::Entity body = made.value_or(api::Entity{});
    const auto playing = character(name);
    world.add<PlayerId>(body, player);
    world.add<gameplay_api::PlayingCharacter>(body, playing);
    world.add<api::Transform>(body, api::Transform{.translation = {x, 0.9F, 0.0F}});
    world.add<api::NetPose>(body, api::NetPose{.translation = {x, 0.9F, 0.0F}});
    gameplay_api::spawn_container(
        world,
        gameplay_api::ItemContainer{.id = bag_id(name),
                                    .kind = ContainerKind::Bag,
                                    .title = "Bag",
                                    .layout = gameplay_api::ContainerLayout::grid(6, 6, 0),
                                    .character = playing.id,
                                    .only_in_safe_area = false,
                                    .drop_command = "bag.put",
                                    .record_owner = gameplay_api::character_record_owner(playing.id),
                                    .record_part = "test_bag"},
        player, std::nullopt);
    return body;
}

class LootApp {
public:
    explicit LootApp(bool safe = true, const WorldLootConfig& config = {}) {
        api::World& world = app.world();
        world.insert_resource(engine_store::RecordStore::in_memory());
        world.insert_resource(api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        world.insert_resource(config);
        install_world_loot(app);
        EXPECT_TRUE(app.finish().has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
        world.insert_resource(areas(safe));
    }

    api::Entity body(const std::string& name, std::uint32_t player, float x) {
        return spawn_body(app.world(), name, name, {.value = player}, x);
    }
    api::Entity pile(std::vector<gameplay_api::GridItem> items,
                     gameplay_api::LootLook look = gameplay_api::LootLook::Drop, const std::string& name = "rat_1") {
        return gameplay_api::spawn_loot_pile(app.world(), name, "Rat's loot", look, 2.0F, {1.0F, 0.0F, 0.0F},
                                             std::move(items));
    }
    void play_as(std::uint32_t player) {
        app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = player};
    }
    void tick() {
        app.run_fixed_tick();
        for (const api::Entity entity : app.world().holders_of<api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) {
            tick();
        }
    }
    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    // Runs the line, expects success, and advances one tick.
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
        tick();
    }
    void expect(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    void stand(api::Entity body, float x) {
        app.world().add<api::Transform>(body, api::Transform{.translation = {x, 0.9F, 0.0F}});
    }
    [[nodiscard]] std::vector<gameplay_api::PlacedItem> items_in(const ContainerId& id) {
        return gameplay_api::container_items(app.world(), id);
    }
    [[nodiscard]] std::vector<gameplay_api::GridItem> pile_items(api::Entity pile) {
        return app.world().get<gameplay_api::LootPileContents>(pile).items;
    }
    [[nodiscard]] std::optional<gameplay_api::CharacterId> opener(api::Entity pile) {
        return app.world().get<gameplay_api::LootPile>(pile).opened_by;
    }
    [[nodiscard]] std::string notice(api::Entity body) {
        const auto* found = app.world().try_get<const gameplay_api::ItemNotice>(body);
        return found != nullptr ? found->text : std::string{};
    }
    void take(ItemUid uid, const std::string& name, std::uint32_t player = 0) {
        const auto moved = gameplay_api::move_item(app.world(), {.value = player}, uid, bag_id(name), 0, 0, false);
        EXPECT_TRUE(moved.has_value()) << (moved ? "" : moved.error().message);
    }
    // The uids saved in a record of the contract's container format.
    [[nodiscard]] std::vector<std::uint64_t> saved(const std::string& owner, const std::string& part) {
        std::vector<std::uint64_t> uids;
        const auto record = app.world().resource<engine_store::RecordStore>().read({.owner = owner, .part = part});
        EXPECT_TRUE(record.has_value());
        if (record && record->has_value()) {
            for (const auto& item : (*record)->data["items"]) {
                uids.push_back(item["uid"].get<std::uint64_t>());
            }
        }
        return uids;
    }
    // The sound ids asked for since the last call.
    [[nodiscard]] std::vector<std::string> heard() {
        auto& events = app.world().resource<api::SoundEvents>();
        std::vector<std::string> ids;
        ids.reserve(events.requests.size());
        for (const auto& event : events.requests) {
            ids.push_back(event.id);
        }
        events.requests.clear();
        return ids;
    }

    api::App app;
};

}  // namespace retreat::modules_world_loot::testing
