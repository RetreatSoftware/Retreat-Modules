// A character's melee state and its timers (port of `state.rs`).
#include <algorithm>
#include <cmath>
#include <optional>

#include "internal.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_melee/config.hpp"

namespace retreat::modules_melee {

void attach_state(engine_api::World& world) {
    std::vector<engine_api::Entity> fresh;
    world.for_each_named_in_name_order<const gameplay_api::PlayingCharacter, const gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayingCharacter&, const gameplay_api::PlayerId&) {
            if (!world.has<MeleeState>(entity) && !world.has<engine_api::RetiredEntity>(entity) &&
                !world.has<engine_api::RemovePhysicsBody>(entity)) {
                fresh.push_back(entity);
            }
        });
    for (const engine_api::Entity body : fresh) {
        world.add<MeleeState>(body);
        world.add<gameplay_api::Guard>(body);
    }
}

void advance_timers(engine_api::World& world) {
    world.for_each_named_in_name_order<MeleeState>([&](engine_api::Entity entity, MeleeState& state) {
        if (world.has<engine_api::RetiredEntity>(entity) || !state.combo.has_value()) {
            return;
        }
        state.combo = state.combo->advanced(1);
    });
}

// A raised guard drains stamina; it drops when the stamina is gone, the character died or it reels from a hit (contract
// HitStun).
void drain_guards(engine_api::World& world) {
    const MeleeConfig& config = world.resource<const MeleeConfig>();
    const engine_api::DurationNs timestep = world.resource<const engine_api::FixedTime>().timestep_ns();
    const float seconds = world.resource<const engine_api::FixedTime>().timestep_seconds();
    const std::int32_t drain_rounded = coresdk_math::to_i32_rounded(config.guard_stamina_per_second *
                                                                    static_cast<float>(gameplay_api::milli) * seconds);
    const auto drain = static_cast<std::uint32_t>(std::max(drain_rounded, 0));
    const std::uint32_t rest = gameplay_api::ticks_from_seconds(config.stamina_rest_seconds, timestep);
    world.for_each_named_in_name_order<gameplay_api::Guard>([&](engine_api::Entity entity, gameplay_api::Guard& guard) {
        if (world.has<engine_api::RetiredEntity>(entity) || !guard.raised) {
            return;
        }
        const auto* health = world.try_get<const gameplay_api::Health>(entity);
        const bool dead = health != nullptr && !health->is_alive();
        bool drop = dead || gameplay_api::is_stunned(world.try_get<const gameplay_api::HitStun>(entity));
        if (auto* vitals = world.try_get<gameplay_api::Vitals>(entity)) {
            gameplay_api::Vitals next = *vitals;
            if (!next.drain_stamina(drain, rest) || next.stamina_milli == 0) {
                drop = true;
            }
            if (!(next == *vitals)) {
                *vitals = next;
            }
        }
        if (drop) {
            guard.raised = false;
        }
    });
}

}  // namespace retreat::modules_melee
