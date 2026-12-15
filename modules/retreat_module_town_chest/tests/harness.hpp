// A minimal world server for the town chest tests (port of the helpers in tests/town_chest/main.rs): a character
// playing in a player slot with a hand-made 6 x 6 bag of swords in place of the bag module, and a chest spot at the
// origin.
#pragma once

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_module_town_chest/module.hpp"

namespace retreat::modules_town_chest::testing {

using engine_store::RecordKey;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase sword;
    sword.id = "sword";
    sword.name = "Sword";
    sword.size = gameplay_api::UVec2{1, 3};
    sword.max_stack = 1;
    sword.rollable = true;
    sword.color = {0.5F, 0.5F, 0.5F};
    gameplay_api::GridItemCatalog data;
    data.bases = {sword};
    data.rarities = {gameplay_api::ItemRarity{
        .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}}};
    return data;
}

// Character `ada-<number>` of the account `ada`.
[[nodiscard]] inline gameplay_api::PlayingCharacter character_of_ada(int number, const std::string& name) {
    return gameplay_api::PlayingCharacter{
        .id = {.value = "ada-" + std::to_string(number)}, .name = name, .account = {.value = "ada"}};
}

[[nodiscard]] inline gameplay_api::PlayingCharacter character() {
    return character_of_ada(1, "Ada");
}

[[nodiscard]] inline ContainerId bag_id() {
    return gameplay_api::container_id(ContainerKind::Bag, character().id);
}
[[nodiscard]] inline ContainerId chest_id() {
    return gameplay_api::container_id(ContainerKind::Chest, character().id);
}

// Enough ticks for an open chest to be read again (the default half second at 64 Hz is 32).
inline constexpr int refresh_ticks = 40;

struct Started {
    engine_api::Entity body{};
    std::vector<ItemUid> swords;
};

// A world server whose records are the given store (several apps on one shared store are several worlds).
class Game {
public:
    explicit Game(engine_store::RecordStore store = engine_store::RecordStore::in_memory(),
                  TownChestConfig config = {}) {
        engine_api::World& world = app.world();
        world.insert_resource(std::move(store));
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        world.insert_resource(config);
        install_town_chest(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
        world.resource<gameplay_api::ServiceSpots>().spots = {gameplay_api::ServiceSpot{
            .kind = std::string(chest_spot_kind), .position = gameplay_api::Vec3{0.0F, 0.0F, 0.0F}, .radius = 2.0F}};
    }

    // `playing`, played by `player`, at `x` with a hand-made bag of `swords` swords.
    Started start_as(PlayerId player, const gameplay_api::PlayingCharacter& playing, float x, std::size_t swords) {
        engine_api::World& world = app.world();
        const auto body = world.spawn_named("character_" + playing.id.value + "_1");
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, player);
        world.add<gameplay_api::PlayingCharacter>(*body, playing);
        world.add<engine_api::Transform>(*body,
                                         engine_api::Transform{.translation = gameplay_api::Vec3{x, 1.0F, 0.0F}});
        const ContainerId bag = gameplay_api::container_id(ContainerKind::Bag, playing.id);
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = bag,
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(6, 6, 0),
                                        .character = playing.id,
                                        .only_in_safe_area = false,
                                        .drop_command = "test_bag.put",
                                        .record_owner = gameplay_api::character_record_owner(playing.id),
                                        .record_part = "test_bag"},
            player, std::nullopt);
        Started started{.body = *body, .swords = {}};
        if (swords > 0) {
            const gameplay_api::GridItem sword{.uid = {},
                                               .base = "sword",
                                               .rarity = "common",
                                               .affixes = {},
                                               .level_requirement = 1,
                                               .quantity = 1,
                                               .size = gameplay_api::UVec2{1, 3}};
            const auto uids = gameplay_api::add_to_container(
                world, player, bag, gameplay_api::NewItems{.unique = std::vector(swords, sword), .stack = std::nullopt},
                {});
            EXPECT_TRUE(uids.has_value()) << (uids ? "" : uids.error().message);
            started.swords = uids.value_or(std::vector<ItemUid>{});
        }
        return started;
    }
    Started start(float x, std::size_t swords) {
        return start_as(PlayerId{.value = 0}, character(), x, swords);
    }

    // One tick; entities the module marked for removal go (the network layer does it in a real game).
    void tick() {
        app.run_fixed_tick();
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }
    void ticks(int count) {
        for (int i = 0; i < count; ++i) {
            tick();
        }
    }
    // What the engine does with a removed entity: keeps it a while, retired.
    void retire_removed() {
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().remove<engine_api::RemoveNetEntity>(entity);
            app.world().add<engine_api::RetiredEntity>(entity, engine_api::RetiredEntity{.since_ns = 0});
        }
    }
    void move_body(engine_api::Entity body, float x) {
        app.world().get<engine_api::Transform>(body).translation.x = x;
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    [[nodiscard]] gameplay_api::ItemNotice notice(const std::string& body_name) {
        const auto body = app.world().find_by_name(body_name);
        const auto* found = body ? app.world().try_get<const gameplay_api::ItemNotice>(*body) : nullptr;
        return found != nullptr ? *found : gameplay_api::ItemNotice{};
    }
    // Runs a player request that must be refused and returns the notice the player got (a refusal is the player's
    // notice, not an error).
    [[nodiscard]] std::string refusal(const std::string& line, const std::string& body_name = "character_ada-1_1") {
        const std::uint32_t before = notice(body_name).serial;
        ok(line);
        const gameplay_api::ItemNotice after = notice(body_name);
        EXPECT_GT(after.serial, before) << "`" << line << "` was not refused";
        return after.text;
    }

    [[nodiscard]] std::uint32_t chest_rows_now() {
        const auto container = gameplay_api::container_of(app.world(), chest_id());
        EXPECT_TRUE(container.has_value());
        return container ? container->layout.rows : 0;
    }

    engine_api::App app;
};

// The uids saved in a record of the contract's container format.
[[nodiscard]] inline std::vector<std::uint64_t> saved_uids(const engine_store::RecordStore& store,
                                                           const std::string& owner, const std::string& part) {
    std::vector<std::uint64_t> uids;
    const auto record = store.read(RecordKey{.owner = owner, .part = part});
    EXPECT_TRUE(record.has_value());
    if (record && record->has_value()) {
        for (const auto& item : (*record)->data["items"]) {
            uids.push_back(item["uid"].get<std::uint64_t>());
        }
    }
    return uids;
}

}  // namespace retreat::modules_town_chest::testing
