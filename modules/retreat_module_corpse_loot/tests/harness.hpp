// A minimal world server for the corpse tests (port of the helpers in tests/corpse_loot/main.rs): Ada with two swords
// in a hand-made bag and one worn, and the means to kill her.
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
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/gate.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/loot.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_corpse_loot/module.hpp"

namespace retreat::modules_corpse_loot::testing {

using engine_store::RecordKey;
using gameplay_api::ContainerKind;
using gameplay_api::PlayerId;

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

[[nodiscard]] inline gameplay_api::GridItem sword() {
    return gameplay_api::GridItem{.uid = {},
                                  .base = "sword",
                                  .rarity = "common",
                                  .affixes = {},
                                  .level_requirement = 1,
                                  .quantity = 1,
                                  .size = gameplay_api::UVec2{1, 3}};
}

[[nodiscard]] inline gameplay_api::PlayingCharacter ada() {
    return gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}};
}

[[nodiscard]] inline gameplay_api::ItemContainer container(ContainerKind kind, const std::string& part) {
    return gameplay_api::ItemContainer{.id = gameplay_api::container_id(kind, ada().id),
                                       .kind = kind,
                                       .title = part,
                                       .layout = kind == ContainerKind::Equipment
                                                     ? gameplay_api::ContainerLayout::equipment()
                                                     : gameplay_api::ContainerLayout::grid(6, 6, 0),
                                       .character = ada().id,
                                       .only_in_safe_area = false,
                                       .drop_command = "",
                                       .record_owner = gameplay_api::character_record_owner(ada().id),
                                       .record_part = part};
}

// What a corpse pile shows on this machine.
struct CorpseView {
    engine_api::Entity entity{};
    gameplay_api::LootPile pile;
    gameplay_api::Vec3 position;
    gameplay_api::LootPileRecord record;
    std::size_t item_count = 0;
};

class Game {
public:
    // A world server on `store`, its world named `world_id`; corpses last `lifetime_seconds`.
    explicit Game(engine_store::RecordStore store = engine_store::RecordStore::in_memory(),
                  const std::string& world_id = "dev", float lifetime_seconds = 1.0F) {
        engine_api::World& world = app.world();
        world.insert_resource(std::move(store));
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        world.insert_resource(CorpseLootConfig{.lifetime_seconds = lifetime_seconds});
        install_corpse_loot(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::GameWorld>().id = world_id;
    }

    // Ada's body at (500, 0.9, 3) with two swords in the bag and one worn; returns the body.
    engine_api::Entity ada_with_items() {
        engine_api::World& world = app.world();
        const auto body = world.spawn_named("ada");
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(*body, ada());
        world.add<engine_api::Transform>(*body,
                                         engine_api::Transform{.translation = gameplay_api::Vec3{500.0F, 0.9F, 3.0F}});
        EXPECT_TRUE(
            gameplay_api::open_container(world, container(ContainerKind::Bag, "test_bag"), PlayerId{.value = 0}));
        EXPECT_TRUE(gameplay_api::open_container(world, container(ContainerKind::Equipment, "test_equipment"),
                                                 PlayerId{.value = 0}));
        const auto added = gameplay_api::add_to_container(
            world, PlayerId{.value = 0}, gameplay_api::container_id(ContainerKind::Bag, ada().id),
            gameplay_api::NewItems{.unique = {sword(), sword()}, .stack = std::nullopt}, {});
        EXPECT_TRUE(added.has_value());
        const auto uids = gameplay_api::allocate_item_uids(world, 1);
        EXPECT_TRUE(uids.has_value());
        gameplay_api::GridItem worn = sword();
        worn.uid = (*uids)[0];
        gameplay_api::ItemTransaction transaction;
        transaction.put = {gameplay_api::PlacedItem{
            .item = worn,
            .place =
                gameplay_api::ItemPlace{.container = gameplay_api::container_id(ContainerKind::Equipment, ada().id),
                                        .x = gameplay_api::equip_slot_index(gameplay_api::EquipSlot::MainHand),
                                        .y = 0,
                                        .rotated = false}}};
        const auto applied = gameplay_api::apply_item_transaction(world, PlayerId{.value = 0}, std::move(transaction));
        EXPECT_TRUE(applied.has_value()) << (applied ? "" : applied.error().message);
        return *body;
    }

    void die(engine_api::Entity body, gameplay_api::CombatFaction faction) {
        const gameplay_api::Vec3 position = app.world().get<engine_api::Transform>(body).translation;
        gameplay_api::write_message(
            app.world(), gameplay_api::CombatantDied{
                             .victim = body, .faction = faction, .killer = std::nullopt, .position = position});
        app.run_fixed_tick();
    }
    void tick() {
        app.run_fixed_tick();
    }

    [[nodiscard]] std::optional<std::size_t> record_items(const RecordKey& key) {
        const auto record = app.world().resource<engine_store::RecordStore>().read(key);
        EXPECT_TRUE(record.has_value());
        if (!record || !record->has_value()) {
            return std::nullopt;
        }
        return (*record)->data["items"].size();
    }

    [[nodiscard]] std::vector<CorpseView> corpses() {
        engine_api::World& world = app.world();
        std::vector<CorpseView> found;
        for (const engine_api::Entity entity : world.holders_of<gameplay_api::LootPileRecord>()) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::RemoveNetEntity>(entity)) {
                continue;
            }
            const auto* pose = world.try_get<const engine_api::NetPose>(entity);
            const auto* pile = world.try_get<const gameplay_api::LootPile>(entity);
            const auto* contents = world.try_get<const gameplay_api::LootPileContents>(entity);
            if (pose == nullptr || pile == nullptr || contents == nullptr) {
                continue;
            }
            found.push_back(CorpseView{.entity = entity,
                                       .pile = *pile,
                                       .position = pose->translation,
                                       .record = world.get<const gameplay_api::LootPileRecord>(entity),
                                       .item_count = contents->items.size()});
        }
        return found;
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }

    engine_api::App app;
};

}  // namespace retreat::modules_corpse_loot::testing
