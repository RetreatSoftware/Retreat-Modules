// A character's ranged state and its timers (port of `attach_state` and `advance_timers` in `lib.rs`).
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_ranged {

void attach_state(engine_api::World& world) {
    std::vector<engine_api::Entity> fresh;
    world.for_each_named_in_name_order<const gameplay_api::PlayingCharacter, const gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayingCharacter&, const gameplay_api::PlayerId&) {
            if (!world.has<RangedState>(entity) && !world.has<engine_api::RetiredEntity>(entity) &&
                !world.has<engine_api::RemovePhysicsBody>(entity)) {
                fresh.push_back(entity);
            }
        });
    for (const engine_api::Entity body : fresh) {
        world.add<RangedState>(body);
    }
}

void advance_timers(engine_api::World& world) {
    world.for_each_named_in_name_order<RangedState>([&](engine_api::Entity entity, RangedState& state) {
        if (!world.has<engine_api::RetiredEntity>(entity) && state.cooldown_ticks > 0) {
            --state.cooldown_ticks;
        }
    });
}

}  // namespace retreat::modules_ranged
