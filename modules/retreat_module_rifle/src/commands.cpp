// `rifle.*` and `assert.rifle_*` (port of commands.rs). Clients may send `rifle.fire` and `rifle.reload`.
#include "retreat_weapon_kit/commands.hpp"

#include <cmath>
#include <expected>
#include <optional>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/lag_compensation.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_rifle/config.hpp"
#include "retreat_weapon_kit/player.hpp"

namespace retreat::modules_rifle {

namespace {

using gameplay_api::Vec3;
using gameplay_api::WeaponKind;

struct Cast {
    Vec3 to;
    std::optional<gameplay_api::PlayerId> target;
};

// Casts from the eyes against the others as they were at `view_tick`: where the shot ends, and the player it hit
// there.
Cast cast_shot(engine_api::World& world, engine_api::Entity shooter, Vec3 from, gameplay_api::LookAngles aim,
               double view_tick) {
    std::vector<engine_api::Entity> exclude = weapon_kit::dead_players(world);
    exclude.push_back(shooter);
    const Vec3 direction = gameplay_api::view_direction(aim);
    const float range = world.resource<RifleConfig>().range;
    const engine_api::RayCast cast{
        .origin = from, .direction = direction, .max_distance = range, .exclude = std::move(exclude)};
    const auto hit = engine_api::cast_ray_at(world, cast, view_tick);
    if (!hit) {
        return Cast{.to = from + direction * range, .target = std::nullopt};
    }
    Cast found{.to = hit->point, .target = std::nullopt};
    if (const auto* player = world.try_get<const gameplay_api::PlayerId>(hit->entity);
        player != nullptr && !world.has<engine_api::RetiredEntity>(hit->entity)) {
        found.target = *player;
    }
    return found;
}

}  // namespace

weapon_kit::WeaponTicks rifle_ticks(engine_api::World& world) {
    const auto& config = world.resource<RifleConfig>();
    return weapon_kit::WeaponTicks::of(config.fire_interval_seconds, config.reload_seconds,
                                       world.resource<engine_api::FixedTime>().timestep_ns());
}

engine_api::CommandResult fire_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    const bool has_view = !args.rest(2).empty();
    if (const auto counted = args.expect_count(has_view ? 3 : 2); !counted) {
        return std::unexpected(counted.error());
    }
    const auto yaw = args.parse<float>(0, "yaw");
    if (!yaw) {
        return std::unexpected(yaw.error());
    }
    const auto pitch = args.parse<float>(1, "pitch");
    if (!pitch) {
        return std::unexpected(pitch.error());
    }
    double view_tick = 0.0;
    if (has_view) {
        const auto parsed = args.parse<double>(2, "view_tick");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        view_tick = *parsed;
    }
    if (!(std::isfinite(*yaw) && std::isfinite(*pitch) && std::isfinite(view_tick))) {
        return std::unexpected(args.failure("the numbers must be finite"));
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto shooter = gameplay_api::character_of(world, *player);
    if (!shooter) {
        return gameplay_api::refused(world, args, "the player has no character");
    }
    if (!weapon_kit::may_fight(world, *shooter)) {
        return gameplay_api::refused(world, args, "the player is dead or the match is over");
    }
    std::optional<gameplay_api::Inventory> carried;
    if (const auto* inventory = world.try_get<const gameplay_api::Inventory>(*shooter)) {
        carried = *inventory;
    }
    const auto& catalog = world.resource<gameplay_api::ItemCatalog>();
    if (!gameplay_api::owns_weapon(carried ? &*carried : nullptr, catalog, WeaponKind::Rifle)) {
        return gameplay_api::refused(world, args, "the player does not carry this weapon");
    }
    const auto* transform = world.try_get<const engine_api::Transform>(*shooter);
    auto* weapons = world.try_get<gameplay_api::Weapons>(*shooter);
    auto* rifle = world.try_get<RifleState>(*shooter);
    const auto* last = world.try_get<const RifleShot>(*shooter);
    if (transform == nullptr || weapons == nullptr || rifle == nullptr || last == nullptr ||
        weapons->of(WeaponKind::Rifle) == nullptr) {
        return gameplay_api::refused(world, args, "the player has no rifle yet");
    }
    const Vec3 center = transform->translation;
    const std::uint32_t count = last->count + 1;
    gameplay_api::WeaponStatus weapon = *weapons->of(WeaponKind::Rifle);
    RifleState next = *rifle;
    gameplay_api::AmmoSource source{
        .inventory = carried ? &*carried : nullptr, .catalog = &catalog, .weapon = WeaponKind::Rifle};
    if (!weapon_kit::try_fire(weapon, next.cooldown_ticks, rifle_ticks(world), source)) {
        return gameplay_api::refused(world, args, "the rifle is not ready");
    }
    weapons->put(weapon);
    *rifle = next;
    if (carried) {
        world.add<gameplay_api::Inventory>(*shooter, std::move(*carried));
    }
    gameplay_api::write_message(world, gameplay_api::PlayerFired{.player = *player});
    const Vec3 from = world.resource<gameplay_api::CharacterSize>().eye(center);
    const gameplay_api::LookAngles aim{.yaw = *yaw, .pitch = *pitch};
    const Cast cast = cast_shot(world, *shooter, from, aim, view_tick);
    const RifleShot shot{.count = count, .from = from, .to = cast.to};
    world.add<RifleShot>(*shooter, shot);
    play_shot(world, *player, shot, engine_api::EffectTime::Present);
    // A client only predicts its ammo and the look: hits are the server's to decide.
    if (!world.resource<engine_api::NetLocalClient>().client_id && cast.target) {
        gameplay_api::write_message(world, gameplay_api::DamageRequested{.target = *cast.target,
                                                                         .amount = world.resource<RifleConfig>().damage,
                                                                         .attacker = *player,
                                                                         .cause = gameplay_api::DamageCause::Hitscan});
    }
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult reload_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    return weapon_kit::reload_weapon(world, args, WeaponKind::Rifle, rifle_ticks(world));
}

engine_api::CommandResult assert_ammo_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    return weapon_kit::assert_weapon(world, args, WeaponKind::Rifle, "rounds",
                                     [](const gameplay_api::WeaponStatus& weapon) { return weapon.ammo; });
}

engine_api::CommandResult assert_hits_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    return weapon_kit::assert_weapon(world, args, WeaponKind::Rifle, "hits",
                                     [](const gameplay_api::WeaponStatus& weapon) { return weapon.hits_landed; });
}

}  // namespace retreat::modules_rifle
