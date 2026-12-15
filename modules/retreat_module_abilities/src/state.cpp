// A caster's ability state and its timers (port of `attach_state` and `advance_timers` in `lib.rs`).
#include <algorithm>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/progression.hpp"
#include "retreat_gameplay_api/stats.hpp"

namespace retreat::modules_abilities {

void attach_state(engine_api::World& world) {
    std::vector<engine_api::Entity> fresh;
    world.for_each_named_in_name_order<const gameplay_api::PlayingCharacter, const gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayingCharacter&, const gameplay_api::PlayerId&) {
            if (!world.has<gameplay_api::AbilityCooldowns>(entity) && !world.has<engine_api::RetiredEntity>(entity) &&
                !world.has<engine_api::RemovePhysicsBody>(entity)) {
                fresh.push_back(entity);
            }
        });
    for (const engine_api::Entity body : fresh) {
        world.add<gameplay_api::AbilityCooldowns>(body);
        world.add<PendingCast>(body);
    }
}

// Cooldowns and buffs count down every tick.
void advance_timers(engine_api::World& world) {
    world.for_each_named_in_name_order<gameplay_api::AbilityCooldowns>(
        [&](engine_api::Entity entity, gameplay_api::AbilityCooldowns& state) {
            if (world.has<engine_api::RetiredEntity>(entity)) {
                return;
            }
            if (!state.cooldowns.empty()) {
                state.advance();
            }
            // Buffs count down only on bodies that cast (as in Rust).
            auto* buffs = world.try_get<gameplay_api::ActiveBuffs>(entity);
            if (buffs == nullptr || buffs->buffs.empty()) {
                return;
            }
            for (gameplay_api::Buff& buff : buffs->buffs) {
                buff.ticks_left = buff.ticks_left > 0 ? buff.ticks_left - 1 : 0;
            }
            std::erase_if(buffs->buffs, [](const gameplay_api::Buff& buff) { return buff.ticks_left == 0; });
        });
}

}  // namespace retreat::modules_abilities
