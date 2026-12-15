// Demo setup shared by the previews of the item modules (item_rolls, grid_inventory, equipment, container_ui,
// town_chest, wallet, corpse_loot): one playing character and a small item catalog, so a verify script can use the
// item commands without the account and player_spawn modules. Every function is idempotent, so several previews of
// one run can each call it.
//
// The character is `character_ada-1_1` (character `ada-1`, account `ada`, player 0, the solo player), standing at the
// origin; records are in memory.
#pragma once

#include <array>
#include <expected>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/grid_item.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/wallet.hpp"

namespace retreat::preview::demo_items {

// The demo catalog: weapons, armour, a shield and gold, four rarities and five affixes.
[[nodiscard]] inline gameplay_api::GridItemCatalog demo_catalog() {
    using gameplay_api::EquipSlot;
    const auto base = [](const char* id, const char* name, std::uint32_t w, std::uint32_t h,
                         std::vector<EquipSlot> slots, std::vector<std::string> pool, std::array<float, 3> color) {
        gameplay_api::ItemBase made;
        made.id = id;
        made.name = name;
        made.size = gameplay_api::UVec2{w, h};
        made.slots = std::move(slots);
        made.max_stack = 1;
        made.rollable = true;
        made.affix_pool = std::move(pool);
        made.color = color;
        return made;
    };
    gameplay_api::GridItemCatalog data;
    data.bases.push_back(
        base("short_sword", "Short sword", 1, 3, {EquipSlot::MainHand}, {"strength", "agility"}, {0.55F, 0.55F, 0.6F}));
    gameplay_api::ItemBase great =
        base("great_sword", "Great sword", 2, 4, {EquipSlot::MainHand}, {"strength", "vitality"}, {0.5F, 0.5F, 0.65F});
    great.two_handed = true;
    data.bases.push_back(std::move(great));
    gameplay_api::ItemBase shield =
        base("shield", "Shield", 2, 2, {EquipSlot::OffHand}, {"vitality"}, {0.45F, 0.35F, 0.25F});
    shield.shield = true;
    data.bases.push_back(std::move(shield));
    data.bases.push_back(
        base("helm", "Helm", 2, 2, {EquipSlot::Head}, {"vitality", "intelligence"}, {0.6F, 0.6F, 0.65F}));
    data.bases.push_back(
        base("robe", "Robe", 2, 3, {EquipSlot::Chest}, {"intelligence", "vitality"}, {0.4F, 0.3F, 0.55F}));
    data.bases.push_back(base("boots", "Boots", 2, 2, {EquipSlot::Feet}, {"agility"}, {0.35F, 0.25F, 0.2F}));
    gameplay_api::ItemBase gold = base("gold", "Gold", 1, 1, {}, {}, {0.9F, 0.8F, 0.2F});
    gold.max_stack = 100;
    gold.rollable = false;
    data.bases.push_back(std::move(gold));
    const auto rarity = [](const char* id, std::uint32_t weight, std::uint32_t low, std::uint32_t high,
                           std::array<float, 3> color) {
        return gameplay_api::ItemRarity{.id = id, .name = id, .weight = weight, .affixes = {low, high}, .color = color};
    };
    data.rarities = {rarity("common", 60, 0, 0, {1.0F, 1.0F, 1.0F}), rarity("magic", 25, 1, 2, {0.4F, 0.6F, 1.0F}),
                     rarity("rare", 12, 2, 3, {1.0F, 0.9F, 0.3F}), rarity("epic", 3, 3, 4, {0.8F, 0.4F, 1.0F})};
    const auto affix = [](const char* id, std::int32_t min, std::int32_t max, std::int32_t per_level) {
        return gameplay_api::ItemAffix{
            .id = id, .text = std::string("+{} ") + id, .min = min, .max = max, .per_level = per_level};
    };
    data.affixes = {affix("strength", 1, 3, 2), affix("agility", 1, 4, 1), affix("intelligence", 2, 5, 1),
                    affix("vitality", 1, 6, 3)};
    return data;
}

namespace detail {

// `items_demo.play`: spawns the playing character (idempotent, so every script and every module may call it).
inline engine_api::CommandResult play_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    world.resource<gameplay_api::SoloPlayer>().player = gameplay_api::PlayerId{.value = 0};
    constexpr const char* body_name = "character_ada-1_1";
    if (world.find_by_name(body_name).has_value()) {
        return engine_api::CommandOutcome::proceed();
    }
    const auto body = world.spawn_named(body_name);
    world.add<gameplay_api::PlayerId>(*body, gameplay_api::PlayerId{.value = 0});
    world.add<gameplay_api::PlayingCharacter>(
        *body, gameplay_api::PlayingCharacter{.id = {.value = "ada-1"}, .name = "Ada", .account = {.value = "ada"}});
    world.add<engine_api::Transform>(*body, engine_api::Transform{});
    return engine_api::CommandOutcome::proceed();
}

}  // namespace detail

// Gives the world the demo catalog (when it has none) and the command `items_demo.play`, which a script runs to spawn
// the playing character `ada-1` (player 0, the solo player). Records come from the engine host. Call after the
// module's own install function; every previewed item module may call it.
inline void add_demo_character(engine_api::App& app) {
    engine_api::World& world = app.world();
    gameplay_api::add_gameplay_contract(app);
    if (world.resource<gameplay_api::GridItemCatalog>().bases.empty()) {
        world.resource<gameplay_api::GridItemCatalog>() = demo_catalog();
    }
    // The city's services at the character's feet, for the modules that need a spot (wallet, town_chest).
    if (auto& spots = world.resource<gameplay_api::ServiceSpots>().spots; spots.empty()) {
        spots = {gameplay_api::ServiceSpot{
                     .kind = "deposit", .position = gameplay_api::Vec3{0.0F, 0.0F, 0.0F}, .radius = 3.0F},
                 gameplay_api::ServiceSpot{
                     .kind = "town_chest", .position = gameplay_api::Vec3{0.0F, 0.0F, 0.0F}, .radius = 3.0F}};
    }
    const auto* registry = world.try_resource<engine_api::CommandRegistry>();
    if (registry == nullptr || !registry->contains("items_demo.play")) {
        engine_api::register_command(app, "items_demo.play", "items_demo.play", &detail::play_command);
    }
}

}  // namespace retreat::preview::demo_items
