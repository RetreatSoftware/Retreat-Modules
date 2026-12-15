// The burst's and the specials' area hit (Rust `burst.rs`, sim part).
#include "retreat_module_monsters/burst.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "flat.hpp"
#include "retreat_combat_kit/who.hpp"
#include "retreat_coresdk_math/quat.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/intangible.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::modules_monsters {

namespace {

namespace math = coresdk_math;

constexpr float tau = 2.0F * std::numbers::pi_v<float>;
constexpr float radians_per_degree = 0.017453292F;
// A ray this much short of a target's middle still counts as reaching it.
constexpr float wall_tolerance = 0.05F;

struct Combatant {
    std::string name;
    engine_api::Entity entity;
    Vec3 at;
};

bool behind_a_wall(engine_api::World& world, const Vec3& from, const Vec3& to,
                   const std::vector<engine_api::Entity>& exclude) {
    const Vec3 offset = to - from;
    const float distance = math::length(offset);
    const std::optional<Vec3> direction = try_normalize(offset);
    if (!direction) {
        return false;
    }
    const std::optional<engine_api::CastHit> wall = engine_api::cast_ray(
        world,
        engine_api::RayCast{.origin = from, .direction = *direction, .max_distance = distance, .exclude = exclude});
    return wall.has_value() && wall->distance < distance - wall_tolerance;
}

}  // namespace

bool in_burst(const Vec3& feet, float radius, const Vec3& middle) {
    return flat_distance(feet, middle) <= radius;
}

std::vector<FragmentFlight> fragment_flights(const MonsterFragments& fragments, const Vec3& feet, float yaw) {
    const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(yaw);
    const Vec3 left = axes.right * -1.0F;
    const Vec3 from = feet + axes.forward * fragments.from_forward + left * fragments.from_side +
                      Vec3{0.0F, 1.0F, 0.0F} * fragments.from_height;
    const float pitch = fragments.pitch_degrees * radians_per_degree;
    std::vector<FragmentFlight> flights;
    for (std::uint32_t index = 0; index < fragments.count; ++index) {
        const float turn = tau * static_cast<float>(index) / static_cast<float>(fragments.count);
        const Vec3 flat = math::rotate(math::quat_from_axis_angle(Vec3{0.0F, 1.0F, 0.0F}, turn), axes.forward);
        const Vec3 direction = flat * math::cosine(pitch) + Vec3{0.0F, 1.0F, 0.0F} * math::sine(pitch);
        flights.push_back(FragmentFlight{.from = from, .velocity = direction * fragments.speed});
    }
    return flights;
}

std::vector<engine_api::Entity> area_hits_where(engine_api::World& world, engine_api::Entity attacker,
                                                std::uint32_t damage, const std::vector<engine_api::Entity>& already,
                                                const HitSources& reach) {
    std::vector<Combatant> combatants;
    world.for_each_named_in_name_order<const gameplay_api::CombatFaction, const engine_api::Transform>(
        [&](engine_api::Entity entity, const gameplay_api::CombatFaction&, const engine_api::Transform& transform) {
            if (world.has<engine_api::RetiredEntity>(entity) || world.has<engine_api::Intangible>(entity)) {
                return;
            }
            combatants.push_back(Combatant{.name = std::string(world.name_of(entity).value_or("")),
                                           .entity = entity,
                                           .at = transform.translation});
        });
    // Combatants never shield each other: only walls (any other body) stop the hit.
    std::vector<engine_api::Entity> exclude;
    exclude.reserve(combatants.size());
    for (const Combatant& combatant : combatants) {
        exclude.push_back(combatant.entity);
    }
    for (const engine_api::Entity dead : combat_kit::dead_combatants(world)) {
        exclude.push_back(dead);
    }
    std::vector<engine_api::Entity> hit;
    for (const Combatant& combatant : combatants) {
        const engine_api::Entity target = combatant.entity;
        if (target == attacker || std::ranges::find(already, target) != already.end() ||
            !combat_kit::may_harm(world, attacker, target)) {
            continue;
        }
        const std::vector<Vec3> sources = reach(combatant.at);
        const auto from = std::ranges::find_if(
            sources, [&](const Vec3& source) { return !behind_a_wall(world, source, combatant.at, exclude); });
        if (from == sources.end()) {
            continue;
        }
        gameplay_api::write_message(world, gameplay_api::HitRequested{.target = target,
                                                                      .attacker = attacker,
                                                                      .amount = damage,
                                                                      .kind = gameplay_api::HitKind::Melee,
                                                                      .from = *from});
        hit.push_back(target);
    }
    return hit;
}

std::vector<engine_api::Entity> burst_hits(engine_api::World& world, engine_api::Entity attacker, const Vec3& middle,
                                           const Vec3& feet, float radius, std::uint32_t damage) {
    return area_hits(world, attacker, {{middle, feet}}, radius, damage);
}

std::vector<engine_api::Entity> area_hits(engine_api::World& world, engine_api::Entity attacker,
                                          const std::vector<std::pair<Vec3, Vec3>>& circles_middle_feet, float radius,
                                          std::uint32_t damage) {
    return area_hits_where(world, attacker, damage, {}, [&](const Vec3& at) {
        std::vector<Vec3> sources;
        for (const auto& [middle, feet] : circles_middle_feet) {
            if (in_burst(feet, radius, at)) {
                sources.push_back(middle);
            }
        }
        return sources;
    });
}

}  // namespace retreat::modules_monsters
