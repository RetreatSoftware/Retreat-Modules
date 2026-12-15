// The systems that advance the launcher's state (port of state.rs).
#include "retreat_module_projectile_launcher/state.hpp"

#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_gameplay_api/health.hpp"
#include "retreat_gameplay_api/item.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_projectile_launcher/config.hpp"
#include "retreat_weapon_kit/inventory.hpp"
#include "retreat_weapon_kit/sound.hpp"

namespace retreat::modules_projectile_launcher {

using gameplay_api::WeaponKind;

weapon_kit::WeaponTicks launcher_ticks(engine_api::World& world) {
    const auto& config = world.resource<LauncherConfig>();
    return weapon_kit::WeaponTicks::of(config.fire_interval_seconds, config.reload_seconds,
                                       world.resource<engine_api::FixedTime>().timestep_ns());
}

// Every player gets a loaded launcher.
void attach_launchers(engine_api::World& world) {
    std::vector<engine_api::Entity> unarmed;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId&) {
            if (!world.has<LauncherState>(entity) && !world.has<engine_api::RetiredEntity>(entity)) {
                unarmed.push_back(entity);
            }
        });
    const std::uint32_t magazine = world.resource<LauncherConfig>().magazine;
    for (const engine_api::Entity entity : unarmed) {
        world.add<LauncherState>(entity);
        weapon_kit::equip(world, entity, weapon_kit::loaded(WeaponKind::Launcher, magazine));
    }
}

// One tick of cooldown and reload.
void advance_timers(engine_api::World& world) {
    const weapon_kit::WeaponTicks ticks = launcher_ticks(world);
    const auto& catalog = world.resource<gameplay_api::ItemCatalog>();
    world.for_each_named_in_name_order<gameplay_api::Weapons, LauncherState>(
        [&](engine_api::Entity entity, gameplay_api::Weapons& weapons, LauncherState& launcher) {
            if (world.has<engine_api::RetiredEntity>(entity) || weapons.of(WeaponKind::Launcher) == nullptr) {
                return;
            }
            gameplay_api::WeaponStatus weapon = *weapons.of(WeaponKind::Launcher);
            const auto* health = world.try_get<const gameplay_api::Health>(entity);
            const bool alive = health == nullptr || health->is_alive();
            gameplay_api::AmmoSource source{.inventory = world.try_get<gameplay_api::Inventory>(entity),
                                            .catalog = &catalog,
                                            .weapon = WeaponKind::Launcher};
            weapon_kit::advance_weapon(weapon, launcher.cooldown_ticks, ticks, alive, source);
            weapons.put(weapon);
        });
}

// Counts the rockets that really hurt another player.
void count_rocket_hits(engine_api::World& world) {
    weapon_kit::count_hits(world, WeaponKind::Launcher, [](const gameplay_api::DamageApplied& applied) {
        return applied.cause == gameplay_api::DamageCause::Projectile ||
               applied.cause == gameplay_api::DamageCause::Blast;
    });
}

// A new life starts with a full magazine.
void refill_respawned(engine_api::World& world) {
    for (const auto& message : gameplay_api::read_messages<gameplay_api::PlayerRespawned>(world)) {
        world.for_each_named_in_name_order<const gameplay_api::PlayerId, gameplay_api::Weapons, LauncherState>(
            [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, gameplay_api::Weapons& weapons,
                LauncherState& launcher) {
                if (world.has<engine_api::RetiredEntity>(entity) || player != message.player) {
                    return;
                }
                if (gameplay_api::WeaponStatus* weapon = weapons.of_mut(WeaponKind::Launcher)) {
                    weapon->ammo = weapon->magazine;
                    weapon->reload_ticks_left = 0;
                    launcher.cooldown_ticks = 0;
                }
            });
    }
}

// A new match starts without the old one's rockets.
void remove_rockets(engine_api::World& world) {
    if (gameplay_api::read_messages<gameplay_api::MatchRestarted>(world).empty()) {
        return;
    }
    std::vector<engine_api::Entity> rockets;
    world.for_each_named_in_name_order<const Rocket>([&](engine_api::Entity entity, const Rocket&) {
        if (!world.has<engine_api::RetiredEntity>(entity)) {
            rockets.push_back(entity);
        }
    });
    for (const engine_api::Entity rocket : rockets) {
        world.add<engine_api::RemoveNetEntity>(rocket);
    }
}

// This machine's player hears its launcher reload.
void play_own_reload(engine_api::World& world) {
    const auto local = gameplay_api::local_player_id(world.resource<engine_api::NetLocalClient>(),
                                                     world.resource<gameplay_api::SoloPlayer>());
    const auto& config = world.resource<LauncherConfig>();
    const gameplay_api::SoundCue* cue = config.reload_sound ? &*config.reload_sound : nullptr;
    world.for_each_named_in_name_order<const gameplay_api::PlayerId, const gameplay_api::Weapons, const LauncherState>(
        [&](engine_api::Entity entity, const gameplay_api::PlayerId& player, const gameplay_api::Weapons& weapons,
            const LauncherState& launcher) {
            const gameplay_api::WeaponStatus* weapon = weapons.of(WeaponKind::Launcher);
            if (!world.has<engine_api::RetiredEntity>(entity) && local == player && weapon != nullptr) {
                weapon_kit::play_reload(world.resource<engine_api::SoundEvents>(), cue, player, *weapon,
                                        launcher.shots);
            }
        });
}

}  // namespace retreat::modules_projectile_launcher
