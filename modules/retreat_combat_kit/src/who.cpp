#include "retreat_combat_kit/who.hpp"

#include "retreat_engine_api/name.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"

namespace retreat::combat_kit {

namespace {
template <typename T>
std::optional<T> copy_of(engine_api::World& world, std::optional<engine_api::Entity> entity) {
    if (!entity) {
        return std::nullopt;
    }
    const T* found = world.try_get<const T>(*entity);
    return found != nullptr ? std::optional<T>(*found) : std::nullopt;
}
}  // namespace

std::optional<engine_api::Entity> local_body(engine_api::World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto body = gameplay_api::character_of(world, *player);
    if (!body || !world.has<gameplay_api::PlayerId>(*body) || world.has<engine_api::RemoveNetEntity>(*body)) {
        return std::nullopt;
    }
    return body;
}

bool is_alive(engine_api::World& world, engine_api::Entity entity) {
    const auto* health = world.try_get<const gameplay_api::Health>(entity);
    return health == nullptr || health->is_alive();
}

bool is_hit_stunned(engine_api::World& world, engine_api::Entity entity) {
    return gameplay_api::is_stunned(world.try_get<const gameplay_api::HitStun>(entity));
}

std::vector<engine_api::Entity> dead_combatants(engine_api::World& world) {
    std::vector<engine_api::Entity> dead;
    world.for_each_named_in_name_order<const gameplay_api::Health>(
        [&](engine_api::Entity entity, const gameplay_api::Health& health) {
            if (!world.has<engine_api::RetiredEntity>(entity) && !health.is_alive()) {
                dead.push_back(entity);
            }
        });
    return dead;
}

std::optional<gameplay_api::AreaRules> area_rules_at(engine_api::World& world, gameplay_api::Vec3 position) {
    const auto* areas = world.try_resource<gameplay_api::MapAreas>();
    const gameplay_api::Area* area = areas != nullptr ? areas->at(position) : nullptr;
    return area != nullptr ? std::optional(area->rules) : std::nullopt;
}

bool may_harm(engine_api::World& world, std::optional<engine_api::Entity> attacker, engine_api::Entity target) {
    if (attacker == target || !is_alive(world, target)) {
        return false;
    }
    // Arrival protection (crawler phase 4): a protected character is not hurt.
    if (world.has<gameplay_api::Protection>(target)) {
        return false;
    }
    const auto target_faction = copy_of<gameplay_api::CombatFaction>(world, target);
    if (!target_faction) {
        return false;
    }
    const auto attacker_faction = copy_of<gameplay_api::CombatFaction>(world, attacker);
    const auto* transform = world.try_get<const engine_api::Transform>(target);
    const auto rules = area_rules_at(world, transform != nullptr ? transform->translation : gameplay_api::Vec3{});
    return gameplay_api::can_harm(attacker_faction, *target_faction, rules ? &*rules : nullptr,
                                  gameplay_api::same_party(copy_of<gameplay_api::PartyMember>(world, attacker),
                                                           copy_of<gameplay_api::PartyMember>(world, target)));
}

std::optional<engine_api::Entity> named(engine_api::World& world, std::string_view name) {
    const auto only = world.find_by_name(name);
    if (only) {
        return world.has<engine_api::RetiredEntity>(*only) ? std::nullopt : std::optional(*only);
    }
    if (only.error().code != engine_api::NameErrorCode::Ambiguous) {
        return std::nullopt;
    }
    // A retired entity and a live one may share a name.
    std::optional<engine_api::Entity> result;
    world.for_each_named_in_name_order<>([&](engine_api::Entity entity) {
        if (!result && !world.has<engine_api::RetiredEntity>(entity) && world.name_of(entity) == name) {
            result = entity;
        }
    });
    return result;
}

std::uint32_t power_of(engine_api::World& world, engine_api::Entity body,
                       std::uint32_t (*pick)(const gameplay_api::CharacterStats&)) {
    const auto* stats = world.try_get<const gameplay_api::CharacterStats>(body);
    return stats != nullptr ? pick(*stats) : 100U;
}

}  // namespace retreat::combat_kit
