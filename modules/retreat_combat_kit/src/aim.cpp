#include "retreat_combat_kit/aim.hpp"

#include <cmath>

#include "retreat_combat_kit/who.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/game_camera.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/render_smoothing.hpp"

namespace retreat::combat_kit {

using gameplay_api::Vec3;

namespace {
// Rust's Vec3::try_normalize: empty when the length has no finite positive reciprocal.
std::optional<Vec3> try_normalize(Vec3 value) {
    const float reciprocal = 1.0F / coresdk_math::length(value);
    if (!(std::isfinite(reciprocal) && reciprocal > 0.0F)) {
        return std::nullopt;
    }
    return value * reciprocal;
}
}  // namespace

std::optional<gameplay_api::LookAngles> aim_angles(Vec3 eye, Vec3 target) {
    const auto direction = try_normalize(target - eye);
    if (!direction) {
        return std::nullopt;
    }
    return gameplay_api::LookAngles{.yaw = coresdk_math::arctangent2(-direction->x, -direction->z),
                                    .pitch = coresdk_math::arcsine(coresdk_math::clamp(direction->y, -1.0F, 1.0F))};
}

double view_tick_for(engine_api::World& world, engine_api::Entity own) {
    for (const engine_api::Entity entity : world.holders_of<engine_api::RemoteInterpolation>()) {
        if (entity != own) {
            return engine_api::view_tick_for_input(world.resource<engine_api::NetViewTick>());
        }
    }
    return 0.0;
}

std::optional<gameplay_api::LookAngles> aim_from_view(engine_api::World& world, engine_api::Entity own, Vec3 from,
                                                      float range, double view_tick) {
    std::optional<engine_api::GameCamera> camera;
    world.for_each_named_in_name_order<const engine_api::GameCamera>(
        [&camera](engine_api::Entity, const engine_api::GameCamera& found) {
            if (!camera) {
                camera = found;
            }
        });
    if (!camera) {
        const auto* look = world.try_get<const gameplay_api::LookAngles>(own);
        return look != nullptr ? std::optional(*look) : std::nullopt;
    }
    const auto forward = try_normalize(camera->target - camera->position);
    if (!forward) {
        return std::nullopt;
    }
    // Starts level with the body: what is between the camera and the body is not a target.
    const float along = coresdk_math::dot(from - camera->position, *forward);
    const Vec3 start = camera->position + (*forward * coresdk_math::max_of(along, 0.0F));
    const float reach = range + coresdk_math::length(camera->position - from);
    engine_api::RayCast cast{
        .origin = start, .direction = *forward, .max_distance = reach, .exclude = dead_combatants(world)};
    cast.exclude.push_back(own);
    const auto hit = engine_api::cast_ray_at(world, cast, view_tick);
    return aim_angles(from, hit ? hit->point : start + (*forward * reach));
}

}  // namespace retreat::combat_kit
