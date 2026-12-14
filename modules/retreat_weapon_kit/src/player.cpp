#include "retreat_weapon_kit/player.hpp"

#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::weapon_kit {

std::vector<engine_api::Entity> dead_players(engine_api::World& world) {
    std::vector<engine_api::Entity> dead;
    world.for_each_named_in_name_order<const gameplay_api::Health>(
        [&](engine_api::Entity entity, const gameplay_api::Health& health) {
            if (world.has<gameplay_api::PlayerId>(entity) && !world.has<engine_api::RetiredEntity>(entity) &&
                !health.is_alive()) {
                dead.push_back(entity);
            }
        });
    return dead;
}

bool may_fight(engine_api::World& world, engine_api::Entity character) {
    const auto* health = world.try_get<const gameplay_api::Health>(character);
    bool allowed = health == nullptr || health->is_alive();
    world.for_each_named_in_name_order<const gameplay_api::MatchState>(
        [&](engine_api::Entity entity, const gameplay_api::MatchState& state) {
            if (!world.has<engine_api::RetiredEntity>(entity) && !state.allows_combat()) {
                allowed = false;
            }
        });
    return allowed;
}

}  // namespace retreat::weapon_kit
