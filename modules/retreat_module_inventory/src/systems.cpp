// Creating, filling and emptying inventories (port of systems.rs).
#include <iostream>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_inventory/config.hpp"
#include "retreat_module_inventory/state.hpp"

namespace retreat::modules_inventory {

namespace {

using gameplay_api::Inventory;
using gameplay_api::PlayerId;

// Every player entity with an inventory that is not retired, in name order.
std::vector<engine_api::Entity> carriers(engine_api::World& world) {
    std::vector<engine_api::Entity> found;
    world.for_each_named_in_name_order<const PlayerId, const Inventory>(
        [&](engine_api::Entity entity, const PlayerId&, const Inventory&) {
            if (!world.has<engine_api::RetiredEntity>(entity)) {
                found.push_back(entity);
            }
        });
    return found;
}

Inventory starting_inventory(engine_api::World& world) {
    return world.resource<InventoryConfig>().starting(world.resource<gameplay_api::ItemCatalog>());
}

}  // namespace

void attach_inventories(engine_api::World& world) {
    std::vector<engine_api::Entity> empty;
    world.for_each_named_in_name_order<const PlayerId>([&](engine_api::Entity entity, const PlayerId&) {
        if (!world.has<Inventory>(entity) && !world.has<engine_api::RetiredEntity>(entity)) {
            empty.push_back(entity);
        }
    });
    const Inventory start = starting_inventory(world);
    for (const engine_api::Entity entity : empty) {
        world.add<Inventory>(entity, start);
        world.add<ItemUses>(entity);
    }
}

// Grants in the order they were asked for.
void apply_grants(engine_api::World& world) {
    for (const auto& grant : gameplay_api::read_messages<gameplay_api::GrantRequested>(world)) {
        const auto* item = world.resource<gameplay_api::ItemCatalog>().get(grant.item);
        if (item == nullptr) {
            std::cerr << "inventory: there is no item `" << grant.item.value << "` to grant\n";
            continue;
        }
        for (const engine_api::Entity entity : carriers(world)) {
            const auto* health = world.try_get<const gameplay_api::Health>(entity);
            if (world.get<PlayerId>(entity) == grant.player && (health == nullptr || health->is_alive())) {
                world.get<Inventory>(entity).add(*item, grant.count);
            }
        }
    }
}

void lose_on_death(engine_api::World& world) {
    for (const auto& death : gameplay_api::read_messages<gameplay_api::PlayerDied>(world)) {
        for (const engine_api::Entity entity : carriers(world)) {
            const PlayerId player = world.get<PlayerId>(entity);
            auto& inventory = world.get<Inventory>(entity);
            if (player != death.victim || inventory.stacks().empty()) {
                continue;
            }
            const auto* transform = world.try_get<const engine_api::Transform>(entity);
            gameplay_api::write_message(
                world,
                gameplay_api::ItemsLost{.player = player,
                                        .items = inventory.clear(),
                                        .at = transform != nullptr ? transform->translation : gameplay_api::Vec3{}});
        }
    }
}

// A new match: everyone starts over (also without a health module to respawn anyone).
void reset_on_restart(engine_api::World& world) {
    if (gameplay_api::read_messages<gameplay_api::MatchRestarted>(world).empty()) {
        return;
    }
    const Inventory start = starting_inventory(world);
    world.for_each_named_in_name_order<Inventory>(
        [&start](engine_api::Entity, Inventory& inventory) { inventory = start; });
}

void reset_on_respawn(engine_api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        const Inventory start = starting_inventory(world);
        for (const engine_api::Entity entity : carriers(world)) {
            if (world.get<PlayerId>(entity) == message.player) {
                world.get<Inventory>(entity) = start;
            }
        }
    }
}

}  // namespace retreat::modules_inventory
