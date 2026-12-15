// Placing, taking, dropping and resetting (port of systems.rs). Only the authoritative machine (a server, or a game
// without a network) changes pickups; it never rewinds, so nothing here has to survive a replay.
#include <algorithm>
#include <cstdint>
#include <format>
#include <iostream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/spawn.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_loot/config.hpp"
#include "retreat_module_loot/module.hpp"
#include "retreat_module_loot/state.hpp"

namespace retreat::modules_loot {

namespace {

using gameplay_api::Inventory;
using gameplay_api::ItemStack;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;

// A player takes only what lies about level with its feet (not from a platform above or below).
constexpr float level_tolerance = 1.0F;

// A living player that may take, with what it will carry counting what it takes in this tick.
struct Taker {
    PlayerId player;
    Vec3 feet;
    Inventory inventory;
};

// What one player took in this tick.
struct Taken {
    PlayerId player;
    std::optional<std::string> kind;
    std::vector<ItemStack> items;
};

struct Shared {
    std::vector<ItemStack> taken;
    std::vector<ItemStack> left;
};

// What a player with `inventory` would get from `contents`, and what would stay.
Shared share(Inventory& inventory, const std::vector<ItemStack>& contents, const gameplay_api::ItemCatalog& catalog) {
    Shared result;
    for (const ItemStack& stack : contents) {
        const auto* item = catalog.get(stack.item);
        const std::uint32_t added = item != nullptr ? inventory.add(*item, stack.count) : 0;
        if (added > 0) {
            result.taken.push_back(ItemStack{.item = stack.item, .count = added});
        }
        if (added < stack.count) {
            result.left.push_back(ItemStack{.item = stack.item, .count = stack.count - added});
        }
    }
    return result;
}

// Adds to `all`, keeping one entry per player; the kind is that of what it took last.
void note(std::vector<Taken>& all, PlayerId player, const std::optional<std::string>& kind,
          const std::vector<ItemStack>& items) {
    const auto found = std::ranges::find(all, player, &Taken::player);
    if (found == all.end()) {
        all.push_back(Taken{.player = player, .kind = kind, .items = items});
        return;
    }
    found->kind = kind;
    found->items.insert(found->items.end(), items.begin(), items.end());
}

bool match_allows_combat(engine_api::World& world) {
    bool allowed = true;
    world.for_each_named_in_name_order<const gameplay_api::MatchState>(
        [&](engine_api::Entity entity, const gameplay_api::MatchState& match) {
            allowed = allowed && (world.has<engine_api::RetiredEntity>(entity) || match.allows_combat());
        });
    return allowed;
}

std::vector<engine_api::Entity> live_pickups(engine_api::World& world) {
    std::vector<engine_api::Entity> found;
    world.for_each_named_in_name_order<const Pickup>([&](engine_api::Entity entity, const Pickup&) {
        if (!world.has<engine_api::RetiredEntity>(entity)) {
            found.push_back(entity);
        }
    });
    return found;
}

// A new pickup entity; a taken name is a bug worth a line, not a crash.
void spawn_pickup(engine_api::World& world, const std::string& name, Pickup pickup, Vec3 at) {
    const auto entity = world.spawn_named(name);
    if (!entity) {
        std::cerr << "loot: cannot spawn `" << name << "`: " << entity.error().message << "\n";
        return;
    }
    world.add<Pickup>(*entity, std::move(pickup));
    world.add<engine_api::NetPose>(*entity, engine_api::NetPose{.translation = at});
}

}  // namespace

// Every player gets the record of what it last picked up.
void attach_records(engine_api::World& world) {
    std::vector<engine_api::Entity> silent;
    world.for_each_named_in_name_order<const PlayerId>([&](engine_api::Entity entity, const PlayerId&) {
        if (!world.has<gameplay_api::LastPickup>(entity) && !world.has<engine_api::RetiredEntity>(entity)) {
            silent.push_back(entity);
        }
    });
    for (const engine_api::Entity entity : silent) {
        world.add<gameplay_api::LastPickup>(entity);
    }
}

// Puts a pickup at every spot that has none yet.
void place_spot_pickups(engine_api::World& world) {
    if (world.resource<engine_api::NetLocalClient>().client_id) {
        return;
    }
    const auto& config = world.resource<LootConfig>();
    for (const auto& spot : world.resource<gameplay_api::PickupSpots>().spots) {
        const std::string name = "pickup/" + spot.name;
        if (config.kind(spot.kind) == nullptr || world.find_by_name(name)) {
            continue;
        }
        Pickup pickup{.contents = {}, .origin = PickupOrigin::spot(spot.kind)};
        for (const auto& [item, count] : config.kind(spot.kind)->contents) {
            pickup.contents.push_back(ItemStack{.item = item, .count = count});
        }
        spawn_pickup(world, name, std::move(pickup), spot.feet + Vec3{0.0F, hover_height, 0.0F});
    }
}

// One tick of the respawn delays and of the drops' time. Clients count too (a timer they can predict, so it costs no
// corrections); only the authority removes.
void advance_timers(engine_api::World& world) {
    const bool authority = !world.resource<engine_api::NetLocalClient>().client_id;
    for (const engine_api::Entity entity : live_pickups(world)) {
        auto& pickup = world.get<Pickup>(entity);
        if (pickup.origin.ticks_left > 0) {
            pickup.origin.ticks_left -= 1;
        }
        if (pickup.origin.kind == PickupOrigin::Kind::Drop && pickup.origin.ticks_left == 0 && authority) {
            world.add<engine_api::RemoveNetEntity>(entity);
        }
    }
}

void take_pickups(engine_api::World& world) {
    if (world.resource<engine_api::NetLocalClient>().client_id || !match_allows_combat(world)) {
        return;
    }
    // A player that respawns this tick is alive but still lies where it died (it is moved at the end of the tick): it
    // takes nothing there.
    std::vector<PlayerId> respawned;
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        respawned.push_back(message.player);
    }
    const gameplay_api::CharacterSize size = world.resource<gameplay_api::CharacterSize>();
    std::vector<Taker> takers;
    world.for_each_named_in_name_order<const PlayerId, const engine_api::Transform, const Inventory>(
        [&](engine_api::Entity entity, const PlayerId& player, const engine_api::Transform& transform,
            const Inventory& inventory) {
            const auto* health = world.try_get<const gameplay_api::Health>(entity);
            if (world.has<engine_api::RetiredEntity>(entity) || (health != nullptr && !health->is_alive()) ||
                std::ranges::contains(respawned, player)) {
                return;
            }
            takers.push_back(Taker{.player = player, .feet = size.feet(transform.translation), .inventory = inventory});
        });
    std::ranges::stable_sort(takers, {}, [](const Taker& taker) { return taker.player.value; });
    const auto& config = world.resource<LootConfig>();
    const auto& catalog = world.resource<gameplay_api::ItemCatalog>();
    const engine_api::DurationNs timestep = world.resource<engine_api::FixedTime>().timestep_ns();
    std::vector<Taken> noted;
    for (const engine_api::Entity entity : live_pickups(world)) {
        const auto* pose = world.try_get<const engine_api::NetPose>(entity);
        if (pose == nullptr || world.has<engine_api::RemoveNetEntity>(entity) ||
            !world.get<Pickup>(entity).is_there()) {
            continue;
        }
        const Vec3 ground = pose->translation - Vec3{0.0F, hover_height, 0.0F};
        for (Taker& taker : takers) {
            const float across = coresdk_math::length(Vec3{taker.feet.x - ground.x, 0.0F, taker.feet.z - ground.z});
            if (across > config.reach || coresdk_math::abs_of(taker.feet.y - ground.y) > level_tolerance) {
                continue;
            }
            Pickup next = world.get<Pickup>(entity);
            Shared got = share(taker.inventory, next.contents, catalog);
            if (got.taken.empty()) {
                continue;
            }
            const bool spot = next.origin.kind == PickupOrigin::Kind::Spot;
            note(noted, taker.player, spot ? std::optional(next.origin.spot_kind) : std::nullopt, got.taken);
            for (const ItemStack& stack : got.taken) {
                gameplay_api::write_message(
                    world,
                    gameplay_api::GrantRequested{.player = taker.player, .item = stack.item, .count = stack.count});
            }
            if (spot) {
                const PickupKind* kind = config.kind(next.origin.spot_kind);
                const float seconds = kind != nullptr ? kind->respawn_seconds : 0.0F;
                next.origin.ticks_left = std::max(gameplay_api::ticks_from_seconds(seconds, timestep), 1U);
            } else {
                next.contents = std::move(got.left);
                if (next.contents.empty()) {
                    world.add<engine_api::RemoveNetEntity>(entity);
                }
            }
            world.get<Pickup>(entity) = std::move(next);
            break;
        }
    }
    for (const Taken& taken : noted) {
        world.for_each_named_in_name_order<const PlayerId, gameplay_api::LastPickup>(
            [&](engine_api::Entity entity, const PlayerId& player, gameplay_api::LastPickup& record) {
                if (world.has<engine_api::RetiredEntity>(entity) || player != taken.player) {
                    return;
                }
                record.count += 1;
                record.kind = taken.kind;
                record.items = taken.items;
            });
    }
}

// What the dead lost lies where they died.
void drop_lost_items(engine_api::World& world) {
    const auto& config = world.resource<LootConfig>();
    const std::uint32_t ticks_left =
        gameplay_api::ticks_from_seconds(config.drop_seconds, world.resource<engine_api::FixedTime>().timestep_ns());
    if (world.resource<engine_api::NetLocalClient>().client_id || ticks_left == 0) {
        return;
    }
    const gameplay_api::CharacterSize size = world.resource<gameplay_api::CharacterSize>();
    for (const auto& loss : gameplay_api::read_messages<gameplay_api::ItemsLost>(world)) {
        auto& dropped = world.resource<DropCounter>();
        const std::string name = std::format("drop/{}/{}", loss.player.value, dropped.next);
        dropped.next += 1;
        spawn_pickup(world, name, Pickup{.contents = loss.items, .origin = PickupOrigin::drop(ticks_left)},
                     size.feet(loss.at) + Vec3{0.0F, hover_height, 0.0F});
    }
}

// A new match: every spot is filled again and the drops are gone.
void reset_on_restart(engine_api::World& world) {
    if (gameplay_api::read_messages<gameplay_api::MatchRestarted>(world).empty() ||
        world.resource<engine_api::NetLocalClient>().client_id) {
        return;
    }
    for (const engine_api::Entity entity : live_pickups(world)) {
        auto& pickup = world.get<Pickup>(entity);
        if (pickup.origin.kind == PickupOrigin::Kind::Spot) {
            pickup.origin.ticks_left = 0;
        } else {
            world.add<engine_api::RemoveNetEntity>(entity);
        }
    }
}

}  // namespace retreat::modules_loot
