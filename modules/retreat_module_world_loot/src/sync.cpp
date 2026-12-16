// Keeping an open pile's contents equal to its window, and closing it.
#include <algorithm>
#include <cmath>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/container.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item_world.hpp"

namespace retreat::modules_world_loot {

namespace {

namespace api = engine_api;

void copy_into_pile(api::World& world, const gameplay_api::ContainerId& id, api::Entity pile) {
    auto placed = gameplay_api::container_items(world, id);
    std::ranges::stable_sort(placed, {}, [](const gameplay_api::PlacedItem& entry) {
        return std::tuple(entry.place.y, entry.place.x, entry.item.uid);
    });
    std::vector<gameplay_api::GridItem> items;
    items.reserve(placed.size());
    for (auto& entry : placed) {
        items.push_back(std::move(entry.item));
    }
    const auto* contents = world.try_get<const gameplay_api::LootPileContents>(pile);
    if (contents == nullptr || contents->items != items) {
        gameplay_api::set_loot_pile_contents(world, pile, std::move(items));
    }
}

void free_pile(api::World& world, api::Entity pile) {
    const auto* shown = world.try_get<const gameplay_api::LootPile>(pile);
    if (shown != nullptr && shown->opened_by) {
        gameplay_api::LootPile freed = *shown;
        freed.opened_by.reset();
        world.add<gameplay_api::LootPile>(pile, std::move(freed));
    }
}

struct OpenWindow {
    gameplay_api::ItemContainer container;
    std::string pile;
};

}  // namespace

void close_loot(api::World& world, const gameplay_api::ContainerId& id) {
    const auto entity = gameplay_api::container_entity(world, id);
    if (!entity) {
        return;
    }
    if (const auto* open = world.try_get<const OpenLootPile>(*entity)) {
        const std::string pile_name = open->pile;
        if (const auto pile = gameplay_api::named_entity(world, pile_name)) {
            copy_into_pile(world, id, *pile);
            free_pile(world, *pile);
        }
    }
    gameplay_api::remove_container(world, id);
}

// Every tick where the game is decided: open piles follow their windows; a window closes when its character is far,
// dead or gone, or its pile is gone; a pile marked open without a window is free.
void follow_open_piles(api::World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    std::vector<OpenWindow> open;
    world.for_each_named_in_name_order<const gameplay_api::ItemContainer, const OpenLootPile>(
        [&](api::Entity entity, const gameplay_api::ItemContainer& container, const OpenLootPile& shows) {
            if (container.kind == gameplay_api::ContainerKind::Loot && !world.has<api::RetiredEntity>(entity) &&
                !world.has<api::RemoveNetEntity>(entity)) {
                open.push_back({.container = container, .pile = shows.pile});
            }
        });
    const float factor = world.resource<WorldLootConfig>().close_reach_factor;
    std::vector<std::string> still_open;
    for (const auto& window : open) {
        const auto pile = gameplay_api::named_entity(world, window.pile);
        const auto body = gameplay_api::body_of_character(world, window.container.character);
        bool near = false;
        if (pile && body) {
            const auto* shown = world.try_get<const gameplay_api::LootPile>(*pile);
            const float reach = (shown != nullptr ? shown->reach : 0.0F) * factor;
            const auto* pose = world.try_get<const api::NetPose>(*pile);
            const Vec3 at = pose != nullptr ? pose->translation : Vec3{};
            const Vec3 feet = feet_of(world, body->entity);
            const auto* health = world.try_get<const gameplay_api::Health>(body->entity);
            const bool alive = health == nullptr || health->is_alive();
            const float dx = at.x - feet.x;
            const float dz = at.z - feet.z;
            near = alive && std::sqrt((dx * dx) + (dz * dz)) <= reach;
        }
        if (near) {
            copy_into_pile(world, window.container.id, *pile);
            still_open.push_back(window.pile);
        } else {
            close_loot(world, window.container.id);
        }
    }
    std::vector<api::Entity> freed;
    world.for_each_named_in_name_order<const gameplay_api::LootPile>(
        [&](api::Entity entity, const gameplay_api::LootPile& shown) {
            if (shown.opened_by && !world.has<api::RetiredEntity>(entity) &&
                std::ranges::find(still_open, std::string(world.name_of(entity).value_or(""))) == still_open.end()) {
                freed.push_back(entity);
            }
        });
    for (const api::Entity pile : freed) {
        free_pile(world, pile);
    }
}

}  // namespace retreat::modules_world_loot
