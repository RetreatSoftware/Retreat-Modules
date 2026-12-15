// Getting health, protection and respawn timers, and coming back to life (port of `respawn.rs`).
#include <algorithm>
#include <utility>
#include <vector>

#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/spawn_choice.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_health/components.hpp"
#include "retreat_module_health/config.hpp"
#include "systems.hpp"

namespace retreat::modules_health {

namespace {

using gameplay_api::Vec3;
using Due = std::vector<std::pair<gameplay_api::PlayerId, engine_api::Entity>>;

void protect(engine_api::World& world, engine_api::Entity entity) {
    const auto timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    const std::uint32_t ticks =
        gameplay_api::ticks_from_seconds(world.resource<HealthConfig>().spawn_protection_seconds, timestep);
    if (ticks > 0) {
        world.add<SpawnProtection>(entity, SpawnProtection{.ticks_left = ticks});
    }
}

// By player id: name order is not player order, and the order of respawns decides who gets which point.
void sort_by_player(Due& due) {
    std::ranges::stable_sort(due, {}, &Due::value_type::first);
}

// Restores health, picks the spawn point (adding it to `occupied`) and tells everyone; protection starts again.
void respawn(engine_api::World& world, engine_api::Entity entity, std::vector<Vec3>& occupied) {
    auto* health = world.try_get<gameplay_api::Health>(entity);
    const auto* player = world.try_get<const gameplay_api::PlayerId>(entity);
    if (health == nullptr || player == nullptr) {
        return;
    }
    health->restore();
    const auto& points = world.resource<gameplay_api::SpawnPoints>().points;
    gameplay_api::SpawnPoint spawn{};
    if (const auto chosen = gameplay_api::choose_spawn_point(points, occupied)) {
        spawn = points[*chosen];
    } else if (const auto* transform = world.try_get<const engine_api::Transform>(entity)) {
        spawn.feet = world.resource<gameplay_api::CharacterSize>().feet(transform->translation);
    }
    occupied.push_back(spawn.feet);
    gameplay_api::write_message(world, gameplay_api::PlayerRespawned{.player = *player, .spawn = spawn});
    world.remove<gameplay_api::RespawnTimer>(entity);
    world.remove<engine_api::Intangible>(entity);
    protect(world, entity);
}

// Counts the entity's protection down, and its respawn timer; true when the respawn delay just ran out.
[[nodiscard]] bool count_down(engine_api::World& world, engine_api::Entity entity) {
    if (auto* protection = world.try_get<SpawnProtection>(entity)) {
        protection->ticks_left -= protection->ticks_left > 0 ? 1U : 0U;
        if (protection->ticks_left == 0) {
            world.remove<SpawnProtection>(entity);
        }
    }
    auto* timer = world.try_get<gameplay_api::RespawnTimer>(entity);
    if (timer == nullptr) {
        return false;
    }
    timer->ticks_left -= timer->ticks_left > 0 ? 1U : 0U;
    return timer->ticks_left == 0;
}

// Where the living players' feet are.
[[nodiscard]] std::vector<Vec3> living_feet(engine_api::World& world) {
    std::vector<Vec3> feet;
    const auto size = world.resource<gameplay_api::CharacterSize>();
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Health,
                                       const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId&, const gameplay_api::Health& health,
            const engine_api::Transform& transform) {
            if (!world.has<engine_api::RetiredEntity>(entity) && health.is_alive()) {
                feet.push_back(size.feet(transform.translation));
            }
        });
    return feet;
}

}  // namespace

// Gives every new player full health and spawn protection.
void attach_health(engine_api::World& world) {
    const std::uint32_t max = world.resource<HealthConfig>().max_health;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId&) {
            if (world.has<gameplay_api::Health>(entity) || world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            world.add<gameplay_api::Health>(entity, gameplay_api::Health::full(max));
            world.add<Life>(entity, Life{});
            protect(world, entity);
        });
}

// Whoever shoots is no longer protected.
void end_protection_on_fire(engine_api::World& world) {
    for (const auto& shot : gameplay_api::read_messages<gameplay_api::PlayerFired>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, const SpawnProtection>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const SpawnProtection&) {
                if (player == shot.player && !world.has<engine_api::RetiredEntity>(entity)) {
                    world.remove<SpawnProtection>(entity);
                }
            });
    }
}

// Counts protection and respawn timers down by one tick; respawns whose delay ran out.
void advance_timers(engine_api::World& world) {
    Due due;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Health>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const gameplay_api::Health&) {
            if (!world.has<engine_api::RetiredEntity>(entity) && count_down(world, entity)) {
                due.emplace_back(player, entity);
            }
        });
    if (due.empty()) {
        return;
    }
    std::vector<Vec3> occupied = living_feet(world);
    sort_by_player(due);
    for (const auto& [player, entity] : due) {
        respawn(world, entity, occupied);
    }
}

// A new match: everyone, dead or alive, starts again.
void respawn_all_on_restart(engine_api::World& world) {
    if (gameplay_api::read_messages<gameplay_api::MatchRestarted>(world).empty()) {
        return;
    }
    Due everyone;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Health>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const gameplay_api::Health&) {
            if (!world.has<engine_api::RetiredEntity>(entity)) {
                everyone.emplace_back(player, entity);
            }
        });
    sort_by_player(everyone);
    std::vector<Vec3> occupied;
    for (const auto& [player, entity] : everyone) {
        respawn(world, entity, occupied);
    }
}

}  // namespace retreat::modules_health
