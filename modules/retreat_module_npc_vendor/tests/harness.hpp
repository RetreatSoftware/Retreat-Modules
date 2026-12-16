// A minimal world server for the npc_vendor tests (port of the helpers in tests/npc_vendor/main.rs): Ada (player 0, a
// solo machine) with a hand-made 4 x 4 bag in place of the bag module, a vendor spot at the origin, records in memory.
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
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/economy.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_module_npc_vendor/module.hpp"

namespace retreat::modules_npc_vendor::testing {

using engine_store::RecordKey;
using gameplay_api::ContainerId;
using gameplay_api::ContainerKind;
using gameplay_api::ItemUid;
using gameplay_api::PlayerId;

[[nodiscard]] inline gameplay_api::ItemBase base_of(const char* id, std::uint32_t w, std::uint32_t h,
                                                    std::uint32_t max_stack) {
    gameplay_api::ItemBase base;
    base.id = id;
    base.name = id;
    base.size = gameplay_api::UVec2{w, h};
    base.max_stack = max_stack;
    base.rollable = max_stack == 1;
    base.color = {0.5F, 0.5F, 0.5F};
    return base;
}

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    gameplay_api::GridItemCatalog data;
    data.bases = {base_of("short_sword", 1, 3, 1), base_of("cap", 2, 2, 1), base_of("gold", 1, 1, 1000)};
    data.rarities = {gameplay_api::ItemRarity{
                         .id = "common", .name = "Common", .weight = 1, .affixes = {0, 0}, .color = {1.0F, 1.0F, 1.0F}},
                     gameplay_api::ItemRarity{
                         .id = "rare", .name = "Rare", .weight = 1, .affixes = {1, 1}, .color = {1.0F, 1.0F, 0.0F}}};
    return data;
}

[[nodiscard]] inline NpcVendorConfig config() {
    NpcVendorConfig made;
    made.stock = {StockItem{.base = "short_sword", .rarity = "common", .level = 1}};
    made.base_values = {{"short_sword", 40}, {"cap", 20}};
    made.rarity_percent = {{"rare", 300}};
    made.affix_percent = 10;
    made.buy_percent = 100;
    made.sell_percent = 50;
    return made;
}

[[nodiscard]] inline gameplay_api::PlayingCharacter ada() {
    return gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}};
}
[[nodiscard]] inline ContainerId bag_id() {
    return gameplay_api::container_id(ContainerKind::Bag, ada().id);
}
[[nodiscard]] inline ContainerId shop_id() {
    return gameplay_api::container_id(ContainerKind::Vendor, ada().id);
}

class Game {
public:
    explicit Game(NpcVendorConfig vendor = config()) {
        engine_api::World& world = app.world();
        world.insert_resource(engine_store::RecordStore::in_memory());
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        world.insert_resource(std::move(vendor));
        install_npc_vendor(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
        world.resource<gameplay_api::ServiceSpots>().spots = {gameplay_api::ServiceSpot{
            .kind = std::string(vendor_spot_kind), .position = gameplay_api::Vec3{0.0F, 0.0F, 0.0F}, .radius = 2.0F}};
    }

    // Ada at `x`, holding `gold` gold in a hand-made 4 x 4 bag.
    engine_api::Entity start(float x, std::uint32_t gold) {
        engine_api::World& world = app.world();
        const auto body = world.spawn_named("character_ada-1_1");
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(*body, ada());
        world.add<engine_api::Transform>(*body,
                                         engine_api::Transform{.translation = gameplay_api::Vec3{x, 0.6F, 0.0F}});
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = bag_id(),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(4, 4, 0),
                                        .character = ada().id,
                                        .only_in_safe_area = false,
                                        .drop_command = "bag.put",
                                        .record_owner = gameplay_api::character_record_owner(ada().id),
                                        .record_part = "bag"},
            PlayerId{.value = 0}, std::nullopt);
        if (gold > 0) {
            const auto added = gameplay_api::add_to_container(
                world, PlayerId{.value = 0}, bag_id(),
                gameplay_api::NewItems{.unique = {},
                                       .stack = gameplay_api::StackAmount{.base = "gold", .quantity = gold}},
                {});
            EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        }
        return *body;
    }

    void add_unique(const char* base, std::uint32_t w, std::uint32_t h) {
        const auto added = gameplay_api::add_to_container(
            app.world(), PlayerId{.value = 0}, bag_id(),
            gameplay_api::NewItems{.unique = {gameplay_api::GridItem{.uid = {},
                                                                     .base = base,
                                                                     .rarity = "common",
                                                                     .affixes = {},
                                                                     .level_requirement = 1,
                                                                     .quantity = 1,
                                                                     .size = gameplay_api::UVec2{w, h}}},
                                   .stack = std::nullopt},
            {});
        EXPECT_TRUE(added.has_value());
    }

    // One tick; entities the module marked for removal go (the network layer does it in a real game).
    void tick() {
        app.run_fixed_tick();
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    // Runs `line` as Ada, then one tick.
    void send(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
        tick();
    }
    [[nodiscard]] std::string notice(engine_api::Entity body) {
        const auto* found = app.world().try_get<const gameplay_api::ItemNotice>(body);
        return found != nullptr ? found->text : std::string{};
    }
    [[nodiscard]] std::vector<std::pair<std::string, std::uint32_t>> bag_items() {
        std::vector<std::pair<std::string, std::uint32_t>> items;
        for (const auto& placed : gameplay_api::container_items(app.world(), bag_id())) {
            items.emplace_back(placed.item.base, placed.item.quantity);
        }
        std::ranges::sort(items);
        return items;
    }
    [[nodiscard]] std::optional<std::uint64_t> saved_balance() {
        const auto record =
            app.world().resource<engine_store::RecordStore>().read(gameplay_api::balance_key(ada().account));
        EXPECT_TRUE(record.has_value());
        if (!record || !record->has_value()) {
            return std::nullopt;
        }
        return (*record)->data["balance"].get<std::uint64_t>();
    }
    void set_balance(std::uint64_t balance) {
        const auto put = app.world().resource<engine_store::RecordStore>().put(
            gameplay_api::balance_key(ada().account), 1, gameplay_api::balance_record(balance));
        EXPECT_TRUE(put.has_value());
    }
    // The display copy of the shop's first offer.
    [[nodiscard]] ItemUid first_copy() {
        const auto items = gameplay_api::container_items(app.world(), shop_id());
        EXPECT_FALSE(items.empty());
        return items.empty() ? ItemUid{} : items.front().item.uid;
    }
    // Drags shop copy `copy` into the bag at `(x, y)`, as the bag's drop does.
    void drag_into_bag(ItemUid copy, std::uint32_t x, std::uint32_t y) {
        const auto moved = gameplay_api::move_item(app.world(), PlayerId{.value = 0}, copy, bag_id(), x, y, false);
        EXPECT_TRUE(moved.has_value()) << (moved ? "" : moved.error().message);
        tick();
    }
    // The sound ids asked for since the last call.
    [[nodiscard]] std::vector<std::string> heard() {
        std::vector<std::string> ids;
        auto& events = app.world().resource<engine_api::SoundEvents>();
        ids.reserve(events.requests.size());
        for (const auto& event : events.requests) {
            ids.push_back(event.id);
        }
        events.requests.clear();
        return ids;
    }

    engine_api::App app;
};

}  // namespace retreat::modules_npc_vendor::testing
