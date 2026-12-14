#include "retreat_combat_kit/flight.hpp"

#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "retreat_combat_kit/who.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/messages.hpp"

namespace retreat::combat_kit {

using gameplay_api::Projectile;
using gameplay_api::Vec3;

namespace {
// When this machine shows a projectile's events: the shooter's own at once, everyone else's when the view of the
// server's past reaches them.
engine_api::EffectTime effect_time(const engine_api::NetLocalClient& client, const Projectile& projectile) {
    if (!client.client_id || (projectile.player && projectile.player->value == *client.client_id)) {
        return engine_api::EffectTime::Present;
    }
    return engine_api::EffectTime::RemoteView;
}

struct Flying {
    std::string name;
    engine_api::Entity entity;
    Projectile projectile;
    engine_api::NetPose pose;
};
}  // namespace

void fly_projectiles(engine_api::World& world, gameplay_api::ProjectileSource source, engine_api::SrgbColor hit_color) {
    std::vector<Flying> flying;
    world.for_each_named_in_name_order<const Projectile, const engine_api::NetPose>(
        [&](engine_api::Entity entity, const Projectile& projectile, const engine_api::NetPose& pose) {
            const auto name = world.name_of(entity);
            if (name && projectile.source == source && !world.has<engine_api::RetiredEntity>(entity)) {
                flying.push_back(
                    {.name = std::string(*name), .entity = entity, .projectile = projectile, .pose = pose});
            }
        });
    if (flying.empty()) {
        return;
    }
    const float dt = world.resource<engine_api::FixedTime>().timestep_seconds();
    const engine_api::NetLocalClient client = world.resource<engine_api::NetLocalClient>();
    for (auto& [name, entity, projectile, pose] : flying) {
        if (projectile.ended > 0) {
            ++projectile.ended;
            if (projectile.ended > projectile_linger_ticks) {
                world.add<engine_api::RemoveNetEntity>(entity);
            }
            world.add<Projectile>(entity, projectile);
            continue;
        }
        const float speed = coresdk_math::length(projectile.velocity);
        const float reciprocal = 1.0F / speed;
        if (!(std::isfinite(reciprocal) && reciprocal > 0.0F)) {
            projectile.ended = 1;
            world.add<Projectile>(entity, projectile);
            continue;
        }
        const Vec3 direction = projectile.velocity * reciprocal;
        const float step = coresdk_math::min_of(speed * dt, projectile.range_left);
        const std::optional<engine_api::Entity> shooter = named(world, projectile.shooter);
        std::vector<engine_api::Entity> exclude = dead_combatants(world);
        if (shooter) {
            exclude.push_back(*shooter);
        }
        const Vec3 start = pose.translation;
        const auto hit = engine_api::cast_shape(
            world, engine_api::ShapeCast{.shape = engine_api::PhysicsShape::ball(projectile.radius),
                                         .origin = start,
                                         .rotation = {},
                                         .direction = direction,
                                         .max_distance = step,
                                         .exclude = std::move(exclude)});
        const float travelled = hit ? hit->distance : step;
        pose.translation = pose.translation + (direction * travelled);
        projectile.range_left -= travelled;
        if (hit || projectile.range_left <= 1.0e-3F) {
            projectile.ended = 1;
            world.resource<engine_api::VisualEffects>().play(
                engine_api::VisualEffect{.id = std::format("{}/end", name),
                                         .position = pose.translation,
                                         .radius = projectile.radius * 3.0F,
                                         .color = Vec3{hit_color.r, hit_color.g, hit_color.b},
                                         .glow = 2.0F,
                                         .ticks = 10,
                                         .time = effect_time(client, projectile)});
            if (!client.client_id && hit && may_harm(world, shooter, hit->entity)) {
                gameplay_api::write_message(world, gameplay_api::HitRequested{.target = hit->entity,
                                                                              .attacker = shooter,
                                                                              .amount = projectile.damage,
                                                                              .kind = projectile.kind,
                                                                              .from = start});
            }
        }
        world.add<Projectile>(entity, projectile);
        world.add<engine_api::NetPose>(entity, pose);
    }
}

}  // namespace retreat::combat_kit
