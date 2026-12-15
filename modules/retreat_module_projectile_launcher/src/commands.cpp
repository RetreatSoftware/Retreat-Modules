// `launcher.*` and `assert.launcher_*` (port of commands.rs). Clients may send `launcher.fire` and `launcher.reload`.
#include "retreat_weapon_kit/commands.hpp"

#include <cmath>
#include <cstdint>
#include <expected>
#include <format>
#include <optional>
#include <utility>

#include "internal.hpp"
#include "retreat_engine_api/net_pose.hpp"
#include "retreat_engine_api/predicted_spawn.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_projectile_launcher/state.hpp"
#include "retreat_weapon_kit/player.hpp"

namespace retreat::modules_projectile_launcher {

using gameplay_api::WeaponKind;

engine_api::CommandResult fire_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(2); !counted) {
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
    if (!(std::isfinite(*yaw) && std::isfinite(*pitch))) {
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
    if (!gameplay_api::owns_weapon(carried ? &*carried : nullptr, catalog, WeaponKind::Launcher)) {
        return gameplay_api::refused(world, args, "the player does not carry this weapon");
    }
    const auto* transform = world.try_get<const engine_api::Transform>(*shooter);
    auto* weapons = world.try_get<gameplay_api::Weapons>(*shooter);
    auto* launcher = world.try_get<LauncherState>(*shooter);
    if (transform == nullptr || weapons == nullptr || launcher == nullptr ||
        weapons->of(WeaponKind::Launcher) == nullptr) {
        return gameplay_api::refused(world, args, "the player has no launcher yet");
    }
    const gameplay_api::Vec3 center = transform->translation;
    gameplay_api::WeaponStatus weapon = *weapons->of(WeaponKind::Launcher);
    LauncherState next = *launcher;
    gameplay_api::AmmoSource source{
        .inventory = carried ? &*carried : nullptr, .catalog = &catalog, .weapon = WeaponKind::Launcher};
    if (!weapon_kit::try_fire(weapon, next.cooldown_ticks, launcher_ticks(world), source)) {
        return gameplay_api::refused(world, args, "the launcher is not ready");
    }
    weapons->put(weapon);
    next.shots += 1;
    *launcher = next;
    if (carried) {
        world.add<gameplay_api::Inventory>(*shooter, std::move(*carried));
    }
    gameplay_api::write_message(world, gameplay_api::PlayerFired{.player = *player});
    const gameplay_api::Vec3 eye = world.resource<gameplay_api::CharacterSize>().eye(center);
    const engine_api::Entity rocket = engine_api::spawn_predicted(world, "rocket");
    world.add<Rocket>(
        rocket, Rocket{.owner = *player, .direction = gameplay_api::view_direction({.yaw = *yaw, .pitch = *pitch})});
    world.add<engine_api::NetPose>(rocket, engine_api::NetPose{.translation = eye});
    world.add<engine_api::Transform>(rocket, engine_api::Transform{.translation = eye});
    return engine_api::CommandOutcome::proceed();
}

engine_api::CommandResult reload_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    return weapon_kit::reload_weapon(world, args, WeaponKind::Launcher, launcher_ticks(world));
}

engine_api::CommandResult assert_ammo_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    return weapon_kit::assert_weapon(world, args, WeaponKind::Launcher, "rockets",
                                     [](const gameplay_api::WeaponStatus& weapon) { return weapon.ammo; });
}

engine_api::CommandResult assert_hits_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    return weapon_kit::assert_weapon(world, args, WeaponKind::Launcher, "hits",
                                     [](const gameplay_api::WeaponStatus& weapon) { return weapon.hits_landed; });
}

// Rockets in flight (exploded ones that linger do not count).
engine_api::CommandResult assert_rockets_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto counted = args.expect_count(1); !counted) {
        return std::unexpected(counted.error());
    }
    const auto expected = args.parse<std::uint32_t>(0, "flying");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    std::uint32_t flying = 0;
    world.for_each_named_in_name_order<const Rocket>([&](engine_api::Entity entity, const Rocket& rocket) {
        flying += !world.has<engine_api::RetiredEntity>(entity) && rocket.exploded == 0 ? 1U : 0U;
    });
    if (flying != *expected) {
        return std::unexpected(args.failure(std::format("{} rockets are flying, expected {}", flying, *expected)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace retreat::modules_projectile_launcher
