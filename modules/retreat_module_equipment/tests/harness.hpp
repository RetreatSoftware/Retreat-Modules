// A minimal app for the equipment tests (port of the helpers in tests/equipment/main.rs): a character playing in
// player 0 and a hand-made 6 x 6 bag in place of the bag module.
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
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_equipment/module.hpp"

namespace retreat::modules_equipment::testing {

using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::EquipSlot;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    const auto base = [](const char* id, std::uint32_t w, std::uint32_t h, EquipSlot slot, bool two_handed) {
        gameplay_api::ItemBase made;
        made.id = id;
        made.name = id;
        made.size = gameplay_api::UVec2{w, h};
        made.slots = {slot};
        made.two_handed = two_handed;
        made.max_stack = 1;
        made.rollable = true;
        made.color = {0.5F, 0.5F, 0.5F};
        return made;
    };
    gameplay_api::GridItemCatalog data;
    data.bases = {base("sword", 1, 3, EquipSlot::MainHand, false), base("greatsword", 1, 4, EquipSlot::MainHand, true),
                  base("shield", 2, 2, EquipSlot::OffHand, false), base("helmet", 2, 2, EquipSlot::Head, false)};
    data.bases[0].weapon = gameplay_api::WeaponProfile{
        .style = gameplay_api::WeaponStyle::OneHanded, .damage = 5, .attack_seconds = 1.0F, .reach = 2.0F, .cost = 1};
    data.bases[2].shield = true;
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

[[nodiscard]] inline std::uint32_t slot(EquipSlot which) {
    return gameplay_api::equip_slot_index(which);
}

class Game {
public:
    Game() {
        engine_api::World& world = app.world();
        world.insert_resource(engine_store::RecordStore::in_memory());
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        install_equipment(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
    }

    engine_api::Entity spawn_body(const std::string& name = "character_ada-1_1") {
        engine_api::World& world = app.world();
        const auto body = world.spawn_named(name);
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(*body, character());
        world.add<engine_api::Transform>(*body, engine_api::Transform{});
        return *body;
    }

    // A playing body and a hand-made 6 x 6 bag holding `bases` (one item each, at free spots).
    std::pair<engine_api::Entity, std::vector<ItemUid>> start(const std::vector<std::string>& bases) {
        const engine_api::Entity body = spawn_body();
        gameplay_api::spawn_container(
            app.world(),
            gameplay_api::ItemContainer{.id = bag_id(),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(6, 6, 0),
                                        .character = character().id,
                                        .only_in_safe_area = false,
                                        .drop_command = "test_bag.put",
                                        .record_owner = "character/ada-1",
                                        .record_part = "test_bag"},
            PlayerId{.value = 0}, std::nullopt);
        app.run_fixed_tick();
        const gameplay_api::GridItemCatalog items = catalog();
        gameplay_api::NewItems added;
        for (const std::string& base : bases) {
            added.unique.push_back(gameplay_api::GridItem{.uid = {},
                                                          .base = base,
                                                          .rarity = "common",
                                                          .affixes = {},
                                                          .level_requirement = base == "helmet" ? 3U : 1U,
                                                          .quantity = 1,
                                                          .size = items.base(base)->size});
        }
        const auto uids =
            gameplay_api::add_to_container(app.world(), PlayerId{.value = 0}, bag_id(), std::move(added), {});
        EXPECT_TRUE(uids.has_value()) << (uids ? "" : uids.error().message);
        return {body, uids.value_or(std::vector<ItemUid>{})};
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }
    void put(ItemUid uid, EquipSlot into) {
        ok("equipment.put " + std::to_string(uid.value) + " " + std::to_string(slot(into)) + " 0 0");
    }

    [[nodiscard]] gameplay_api::ItemNotice notice() {
        const auto body = app.world().find_by_name("character_ada-1_1");
        const auto* found = body ? app.world().try_get<const gameplay_api::ItemNotice>(*body) : nullptr;
        return found != nullptr ? *found : gameplay_api::ItemNotice{};
    }
    // Runs a player request that must be refused and returns the notice the player got.
    [[nodiscard]] std::string refusal(const std::string& line) {
        const std::uint32_t before = notice().serial;
        ok(line);
        const gameplay_api::ItemNotice after = notice();
        EXPECT_GT(after.serial, before) << "`" << line << "` was not refused";
        return after.text;
    }

    engine_api::App app;
};

}  // namespace retreat::modules_equipment::testing
