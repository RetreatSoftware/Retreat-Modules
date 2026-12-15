// Losing hit points and dying (port of `damage.rs`).
#include "retreat_gameplay_api/damage.hpp"

#include <algorithm>
#include <vector>

#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_health/components.hpp"
#include "retreat_module_health/config.hpp"
#include "systems.hpp"

namespace retreat::modules_health {

namespace {

[[nodiscard]] bool combat_allowed(engine_api::World& world) {
    bool allowed = true;
    world.for_each_named_in_name_order<const gameplay_api::MatchState>(
        [&](engine_api::Entity entity, const gameplay_api::MatchState& match) {
            if (!world.has<engine_api::RetiredEntity>(entity)) {
                allowed = allowed && match.allows_combat();
            }
        });
    return allowed;
}

// Takes `request.amount` hit points from a living player: says so, and starts the death when it was the last one.
void hurt(engine_api::World& world, engine_api::Entity entity, gameplay_api::Health& health,
          const gameplay_api::DamageRequested& request) {
    if (request.amount == 0) {
        return;
    }
    const gameplay_api::DamageOutcome result = health.apply_damage(request.amount);
    gameplay_api::write_message(world, gameplay_api::DamageApplied{.target = request.target,
                                                                   .amount = result.applied,
                                                                   .attacker = request.attacker,
                                                                   .cause = request.cause,
                                                                   .remaining = health.current()});
    if (!result.killed) {
        return;
    }
    gameplay_api::write_message(
        world, gameplay_api::PlayerDied{.victim = request.target, .killer = request.attacker, .cause = request.cause});
    // At least one tick: a respawn never happens in the tick of the death.
    const auto timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    const float delay = world.resource<HealthConfig>().respawn_delay_seconds;
    const std::uint32_t ticks = std::max(gameplay_api::ticks_from_seconds(delay, timestep), 1U);
    // The dead are walked through and casts ignore them until they respawn.
    world.add<gameplay_api::RespawnTimer>(entity, gameplay_api::RespawnTimer{.ticks_left = ticks});
    world.add<engine_api::Intangible>(entity);
    world.remove<SpawnProtection>(entity);
}

}  // namespace

// Asks to kill every living player below the fall-out height.
void request_fall_outs(engine_api::World& world) {
    const float fall_out = world.resource<HealthConfig>().fall_out_height;
    std::vector<gameplay_api::PlayerId> fallen;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Health,
                                       const engine_api::Transform>([&](engine_api::Entity entity,
                                                                        const gameplay_api::PlayerId& player,
                                                                        const gameplay_api::Health& health,
                                                                        const engine_api::Transform& transform) {
        if (!world.has<engine_api::RetiredEntity>(entity) && health.is_alive() && transform.translation.y < fall_out) {
            fallen.push_back(player);
        }
    });
    std::ranges::stable_sort(fallen);
    for (const gameplay_api::PlayerId player : fallen) {
        gameplay_api::write_message(world, KillRequested{.player = player});
    }
}

void apply_kills(engine_api::World& world) {
    const bool combat = combat_allowed(world);
    for (const KillRequested& kill : gameplay_api::read_messages<KillRequested>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, gameplay_api::Health>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, gameplay_api::Health& health) {
                if (player == kill.player && combat && health.is_alive() &&
                    !world.has<engine_api::RetiredEntity>(entity)) {
                    hurt(world, entity, health,
                         gameplay_api::DamageRequested{.target = kill.player,
                                                       .amount = health.current(),
                                                       .attacker = std::nullopt,
                                                       .cause = gameplay_api::DamageCause::World});
                }
            });
    }
}

void apply_damage(engine_api::World& world) {
    const bool combat = combat_allowed(world);
    for (const auto& request : gameplay_api::read_messages<gameplay_api::DamageRequested>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, gameplay_api::Health>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, gameplay_api::Health& health) {
                if (player == request.target && combat && health.is_alive() && !world.has<SpawnProtection>(entity) &&
                    !world.has<engine_api::RetiredEntity>(entity)) {
                    hurt(world, entity, health, request);
                }
            });
    }
}

// Restores what used items give, before this tick's damage.
void apply_heals(engine_api::World& world) {
    for (const auto& request : gameplay_api::read_messages<gameplay_api::HealRequested>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, gameplay_api::Health>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, gameplay_api::Health& health) {
                if (player == request.player && health.is_alive() && !world.has<engine_api::RetiredEntity>(entity)) {
                    health.heal(request.amount);
                }
            });
    }
}

}  // namespace retreat::modules_health
