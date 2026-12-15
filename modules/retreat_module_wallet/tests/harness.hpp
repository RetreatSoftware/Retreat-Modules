// A minimal world server for the wallet tests (port of the helpers in tests/wallet/main.rs): a character playing in
// player 0 with a hand-made 2 x 2 bag in place of the bag module, and a deposit spot at the origin.
#pragma once

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/wallet.hpp"
#include "retreat_module_wallet/module.hpp"

namespace retreat::modules_wallet::testing {

using engine_store::RecordKey;
using gameplay_api::ContainerKind;
using gameplay_api::PlayerId;

[[nodiscard]] inline gameplay_api::GridItemCatalog catalog() {
    gameplay_api::ItemBase gold;
    gold.id = "gold";
    gold.name = "Gold";
    gold.size = gameplay_api::UVec2{1, 1};
    gold.max_stack = 100;
    gold.rollable = false;
    gold.color = {0.9F, 0.8F, 0.2F};
    gameplay_api::GridItemCatalog data;
    data.bases = {gold};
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

// Enough ticks for a shown balance to be read again (the default half second at 64 Hz is 32).
inline constexpr int refresh_ticks = 40;

// A world server whose records are the given store (apps on one shared store are the worlds of one game).
class Game {
public:
    explicit Game(engine_store::RecordStore store = engine_store::RecordStore::in_memory()) {
        engine_api::World& world = app.world();
        world.insert_resource(std::move(store));
        world.insert_resource(engine_api::SimulationRng::from_seed(1));
        world.insert_resource(catalog());
        install_wallet(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
        world.resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 0};
        world.resource<gameplay_api::ServiceSpots>().spots = {gameplay_api::ServiceSpot{
            .kind = std::string(deposit_spot_kind), .position = gameplay_api::Vec3{0.0F, 0.0F, 0.0F}, .radius = 2.0F}};
    }

    // A playing body of `playing` at `x` with a hand-made 2 x 2 bag holding `gold`.
    engine_api::Entity start(const gameplay_api::PlayingCharacter& playing, float x, std::uint32_t gold) {
        engine_api::World& world = app.world();
        const engine_api::Entity body = spawn_body(playing, "character_" + playing.id.value + "_1", x);
        gameplay_api::spawn_container(
            world,
            gameplay_api::ItemContainer{.id = gameplay_api::container_id(ContainerKind::Bag, playing.id),
                                        .kind = ContainerKind::Bag,
                                        .title = "Bag",
                                        .layout = gameplay_api::ContainerLayout::grid(2, 2, 0),
                                        .character = playing.id,
                                        .only_in_safe_area = false,
                                        .drop_command = "test_bag.put",
                                        .record_owner = gameplay_api::character_record_owner(playing.id),
                                        .record_part = "test_bag"},
            PlayerId{.value = 0}, std::nullopt);
        if (gold > 0) {
            const auto added = gameplay_api::add_to_container(
                world, PlayerId{.value = 0}, gameplay_api::container_id(ContainerKind::Bag, playing.id),
                gameplay_api::NewItems{.unique = {},
                                       .stack = gameplay_api::StackAmount{.base = "gold", .quantity = gold}},
                {});
            EXPECT_TRUE(added.has_value()) << (added ? "" : added.error().message);
        }
        tick();
        return body;
    }
    engine_api::Entity start(float x, std::uint32_t gold) {
        return start(character(), x, gold);
    }

    engine_api::Entity spawn_body(const gameplay_api::PlayingCharacter& playing, const std::string& name, float x) {
        engine_api::World& world = app.world();
        const auto body = world.spawn_named(name);
        EXPECT_TRUE(body.has_value());
        world.add<PlayerId>(*body, PlayerId{.value = 0});
        world.add<gameplay_api::PlayingCharacter>(*body, playing);
        world.add<engine_api::Transform>(*body,
                                         engine_api::Transform{.translation = gameplay_api::Vec3{x, 1.0F, 0.0F}});
        return *body;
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

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    [[nodiscard]] gameplay_api::ItemNotice notice(const std::string& body_name = "character_ada-1_1") {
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

    [[nodiscard]] std::uint32_t carried_by(const gameplay_api::PlayingCharacter& playing) {
        std::uint32_t total = 0;
        for (const auto& placed :
             gameplay_api::container_items(app.world(), gameplay_api::container_id(ContainerKind::Bag, playing.id))) {
            total += placed.item.quantity;
        }
        return total;
    }
    [[nodiscard]] std::uint32_t carried() {
        return carried_by(character());
    }

    // The saved record data of `owner`/`part` (null when there is none).
    [[nodiscard]] engine_store::Json saved(const std::string& owner, const std::string& part) {
        const auto record =
            app.world().resource<engine_store::RecordStore>().read(RecordKey{.owner = owner, .part = part});
        EXPECT_TRUE(record.has_value());
        if (!record || !record->has_value()) {
            return {};
        }
        return (*record)->data;
    }

    engine_api::App app;
};

}  // namespace retreat::modules_wallet::testing
