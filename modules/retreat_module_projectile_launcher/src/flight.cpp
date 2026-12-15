// Rockets flying and exploding (port of flight.rs). Runs on every machine (clients predict); damage only where the
// simulation is authoritative.
#include "retreat_module_projectile_launcher/flight.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/physics_queries.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/visual_effects.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/time.hpp"
#include "retreat_module_projectile_launcher/state.hpp"
#include "retreat_weapon_kit/player.hpp"

namespace retreat::modules_projectile_launcher {

namespace {

using gameplay_api::PlayerId;
using gameplay_api::Vec3;

// A rocket this young starts its launch sound (a client hears of another's rocket a few ticks late).
constexpr std::uint32_t launch_sound_ticks = 16;
constexpr Vec3 core_color{1.0F, 0.95F, 0.6F};
constexpr Vec3 fire_color{1.0F, 0.5F, 0.1F};
constexpr Vec3 ember_color{0.9F, 0.2F, 0.05F};
// Where the puffs around an explosion are, in blast radii.
constexpr std::array<Vec3, 6> puffs = {Vec3{0.55F, 0.15F, 0.1F},  Vec3{-0.5F, 0.25F, -0.2F}, Vec3{0.1F, 0.6F, -0.15F},
                                       Vec3{-0.15F, 0.2F, 0.55F}, Vec3{0.2F, 0.1F, -0.55F},  Vec3{-0.3F, 0.45F, 0.25F}};

// Whether something that is no character is between the explosion and the middle of the body.
bool behind_a_wall(engine_api::World& world, Vec3 from, Vec3 center,
                   const std::vector<engine_api::Entity>& characters) {
    const Vec3 to = center - from;
    const float length = coresdk_math::length(to);
    if (!(length > 0.0F)) {
        return false;
    }
    const engine_api::RayCast cast{
        .origin = from, .direction = to * (1.0F / length), .max_distance = length, .exclude = characters};
    return engine_api::cast_ray(world, cast).has_value();
}

struct Body {
    PlayerId player;
    engine_api::Entity entity;
    Vec3 center;
};

// Who the explosion hurts and how much, in player order.
std::vector<gameplay_api::DamageRequested> blast_requests(engine_api::World& world, PlayerId owner, Vec3 at,
                                                          std::optional<engine_api::Entity> direct) {
    std::vector<Body> players;
    world.for_each_named_in_name_order<const PlayerId, const engine_api::Transform>(
        [&](engine_api::Entity entity, const PlayerId& player, const engine_api::Transform& transform) {
            if (!world.has<engine_api::RetiredEntity>(entity)) {
                players.push_back(Body{.player = player, .entity = entity, .center = transform.translation});
            }
        });
    std::ranges::stable_sort(players, {}, [](const Body& body) { return body.player.value; });
    std::vector<engine_api::Entity> everyone;
    everyone.reserve(players.size());
    for (const Body& body : players) {
        everyone.push_back(body.entity);
    }
    const std::vector<engine_api::Entity> dead = weapon_kit::dead_players(world);
    const gameplay_api::CharacterSize size = world.resource<gameplay_api::CharacterSize>();
    const LauncherConfig config = world.resource<LauncherConfig>();
    std::vector<gameplay_api::DamageRequested> requests;
    for (const Body& body : players) {
        if (std::ranges::contains(dead, body.entity)) {
            continue;
        }
        const bool is_direct = direct == body.entity;
        const float distance = is_direct ? 0.0F : distance_to_body(at, body.center, size);
        std::uint32_t amount = blast_damage(config, distance);
        if (amount == 0 || (!is_direct && behind_a_wall(world, at, body.center, everyone))) {
            continue;
        }
        if (body.player == owner) {
            amount = amount * config.self_damage_percent / 100;
        }
        requests.push_back(gameplay_api::DamageRequested{
            .target = body.player,
            .amount = amount,
            .attacker = owner,
            .cause = is_direct ? gameplay_api::DamageCause::Projectile : gameplay_api::DamageCause::Blast});
    }
    return requests;
}

// The look and sound everywhere, the damage where this machine decides it.
void explode(engine_api::World& world, const std::string& name, PlayerId owner, Vec3 at,
             std::optional<engine_api::Entity> direct) {
    const engine_api::NetLocalClient client = world.resource<engine_api::NetLocalClient>();
    // Another player's rocket is drawn in the past, so its explosion waits for the view too.
    const engine_api::EffectTime time = gameplay_api::event_time(client, owner);
    const LauncherConfig config = world.resource<LauncherConfig>();
    for (BlastPart& part : blast_look(config.blast_radius)) {
        world.resource<engine_api::VisualEffects>().play(
            engine_api::VisualEffect{.id = std::format("{}/boom/{}", name, part.name),
                                     .position = at + part.offset,
                                     .radius = part.radius,
                                     .color = part.color,
                                     .glow = 2.5F,
                                     .ticks = part.ticks,
                                     .time = time});
    }
    if (config.explosion_sound) {
        world.resource<engine_api::SoundEvents>().play(config.explosion_sound->event(name + "/boom", at, time));
    }
    if (!client.client_id) {
        for (const auto& request : blast_requests(world, owner, at, direct)) {
            gameplay_api::write_message(world, request);
        }
    }
}

}  // namespace

std::vector<BlastPart> blast_look(float radius) {
    const auto part = [radius](std::string name, Vec3 offset, float size, Vec3 color, std::uint32_t ticks) {
        return BlastPart{
            .name = std::move(name), .offset = offset, .radius = radius * size, .color = color, .ticks = ticks};
    };
    std::vector<BlastPart> parts = {part("core", Vec3{}, 0.3F, core_color, 8),
                                    part("fire", Vec3{}, 0.5F, fire_color, 16)};
    for (std::size_t puff = 0; puff < puffs.size(); ++puff) {
        const std::uint32_t ticks = 18 + 3 * (static_cast<std::uint32_t>(puff) % 3);
        parts.push_back(part(std::format("puff{}", puff), puffs.at(puff) * radius, 0.22F, ember_color, ticks));
    }
    return parts;
}

float distance_to_body(Vec3 point, Vec3 center, const gameplay_api::CharacterSize& size) {
    const float half = size.capsule_half_height();
    const float nearest = center.y + coresdk_math::clamp(point.y - center.y, -half, half);
    const float from_axis = coresdk_math::length(point - Vec3{center.x, nearest, center.z});
    return coresdk_math::max_of(from_axis - size.radius, 0.0F);
}

std::uint32_t blast_damage(const LauncherConfig& config, float distance) {
    if (distance > config.blast_radius) {
        return 0;
    }
    const float share = coresdk_math::clamp(distance / config.blast_radius, 0.0F, 1.0F);
    const float fall = static_cast<float>(config.damage - config.edge_damage) * share;
    return config.damage - static_cast<std::uint32_t>(coresdk_math::to_i32_rounded(fall));
}

// Moves every rocket in name order, explodes it on what it meets, and removes it later.
void fly_rockets(engine_api::World& world) {
    struct Flying {
        std::string name;
        engine_api::Entity entity;
        Rocket rocket;
        engine_api::NetPose pose;
    };
    std::vector<Flying> rockets;
    world.for_each_named_in_name_order<const Rocket, const engine_api::NetPose>(
        [&](engine_api::Entity entity, const Rocket& rocket, const engine_api::NetPose& pose) {
            if (!world.has<engine_api::RetiredEntity>(entity)) {
                rockets.push_back(Flying{.name = std::string(world.name_of(entity).value_or("")),
                                         .entity = entity,
                                         .rocket = rocket,
                                         .pose = pose});
            }
        });
    if (rockets.empty()) {
        return;
    }
    const auto& time_step = world.resource<engine_api::FixedTime>();
    const LauncherConfig config = world.resource<LauncherConfig>();
    const std::uint32_t lifetime =
        std::max(gameplay_api::ticks_from_seconds(config.lifetime_seconds, time_step.timestep_ns()), 1U);
    const float step = config.speed * time_step.timestep_seconds();
    for (auto& [name, entity, rocket, pose] : rockets) {
        if (rocket.exploded > 0) {
            rocket.exploded += 1;
            if (rocket.exploded > linger_ticks) {
                world.add<engine_api::RemoveNetEntity>(entity);
            }
        } else {
            rocket.age += 1;
            if (rocket.age <= launch_sound_ticks && config.launch_sound) {
                const auto when = gameplay_api::event_time(world.resource<engine_api::NetLocalClient>(), rocket.owner);
                world.resource<engine_api::SoundEvents>().play(
                    config.launch_sound->event(name + "/launch", pose.translation, when));
            }
            std::vector<engine_api::Entity> exclude = weapon_kit::dead_players(world);
            if (const auto own = gameplay_api::character_of(world, rocket.owner)) {
                exclude.push_back(*own);
            }
            const auto hit = engine_api::cast_shape(
                world, engine_api::ShapeCast{.shape = engine_api::PhysicsShape::ball(config.rocket_radius),
                                             .origin = pose.translation,
                                             .direction = rocket.direction,
                                             .max_distance = step,
                                             .exclude = std::move(exclude)});
            pose.translation = pose.translation + rocket.direction * (hit ? hit->distance : step);
            if (hit || rocket.age >= lifetime) {
                rocket.exploded = 1;
                explode(world, name, rocket.owner, pose.translation, hit ? std::optional(hit->entity) : std::nullopt);
            }
        }
        world.add<Rocket>(entity, rocket);
        world.add<engine_api::NetPose>(entity, pose);
    }
}

}  // namespace retreat::modules_projectile_launcher
