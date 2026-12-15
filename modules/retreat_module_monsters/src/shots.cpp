// A ranged monster's projectile: where it leaves, how it flies (Rust `shots.rs`, sim part).
#include "retreat_module_monsters/shots.hpp"

#include <format>

#include "flat.hpp"
#include "report.hpp"
#include "retreat_combat_kit/flight.hpp"
#include "retreat_coresdk_math/quat.hpp"
#include "retreat_coresdk_math/trig.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/projectile.hpp"
#include "retreat_module_monsters/config.hpp"
#include "systems.hpp"

namespace retreat::modules_monsters {

namespace {
namespace math = coresdk_math;
constexpr float radians_per_degree = 0.017453292F;
}  // namespace

std::pair<Vec3, Vec3> muzzle(const MonsterProjectile& shot, const Vec3& feet, float yaw) {
    // horizontal_axes gives the front and the right; the monster's own frame measures its left.
    const gameplay_api::GroundAxes axes = gameplay_api::horizontal_axes(yaw);
    const Vec3 left = axes.right * -1.0F;
    const Vec3 up{0.0F, 1.0F, 0.0F};
    const Vec3 from = feet + axes.forward * shot.muzzle_forward + left * shot.muzzle_side + up * shot.muzzle_height;
    // The launch direction: the front turned by the socket's own yaw (toward its left) and pitch.
    const math::Quat turn = math::quat_from_axis_angle(up, shot.launch_yaw_degrees * radians_per_degree);
    const Vec3 flat = math::rotate(turn, axes.forward);
    const float pitch = shot.launch_pitch_degrees * radians_per_degree;
    const Vec3 raw = flat * math::cosine(pitch) + up * math::sine(pitch);
    return {from, try_normalize(raw).value_or(axes.forward)};
}

std::string projectile_name(const std::string& monster, std::uint32_t shots) {
    return std::format("spit_{}_{}", monster, shots);
}

void release_projectile(engine_api::World& world, const std::string& monster, engine_api::Entity entity,
                        const Vec3& center, float yaw, const MonsterKind& kind, std::uint32_t shots) {
    if (!kind.ranged.has_value()) {
        return;
    }
    const MonsterProjectile& shot = kind.ranged->projectile;
    const gameplay_api::CharacterSize size = kind.body(world.resource<const gameplay_api::CharacterSize>());
    const auto [from, direction] = muzzle(shot, size.feet(center), yaw);
    const Strength* strength = world.try_get<const Strength>(entity);
    const std::uint32_t damage = scaled(kind.attack.damage, strength != nullptr ? strength->value : 1.0F);
    const auto spawned = world.spawn_named(projectile_name(monster, shots));
    if (!spawned) {
        report_problem(std::format("monster `{}` could not throw its glob: {}", monster, spawned.error().message));
        return;
    }
    world.add<gameplay_api::Projectile>(*spawned,
                                        gameplay_api::Projectile{.source = gameplay_api::ProjectileSource::Monster,
                                                                 .look = gameplay_api::ProjectileLook::Spit,
                                                                 .shooter = monster,
                                                                 .player = std::nullopt,
                                                                 .velocity = direction * shot.speed,
                                                                 .radius = shot.radius,
                                                                 .damage = damage,
                                                                 .kind = gameplay_api::HitKind::Ranged,
                                                                 .range_left = shot.flight,
                                                                 .ended = 0});
    world.add<engine_api::NetPose>(*spawned, engine_api::NetPose{.translation = from});
}

void fly_monster_projectiles(engine_api::World& world) {
    combat_kit::fly_projectiles(world, gameplay_api::ProjectileSource::Monster,
                                engine_api::SrgbColor{0.55F, 0.9F, 0.3F});
}

}  // namespace retreat::modules_monsters
