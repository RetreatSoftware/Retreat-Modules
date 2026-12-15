// What the launcher's source files share. Not public.
#pragma once

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_weapon_kit/rules.hpp"
#include "retreat_weapon_kit/trigger.hpp"

namespace retreat::modules_projectile_launcher {

// What the trigger remembers from the tick before.
struct LauncherTrigger {
    weapon_kit::TriggerMemory memory;
};

[[nodiscard]] weapon_kit::WeaponTicks launcher_ticks(engine_api::World& world);

void send_input(engine_api::World& world);
void attach_launchers(engine_api::World& world);
void advance_timers(engine_api::World& world);
void fly_rockets(engine_api::World& world);
void count_rocket_hits(engine_api::World& world);
void remove_rockets(engine_api::World& world);
void refill_respawned(engine_api::World& world);
void play_own_reload(engine_api::World& world);
void dress_rockets(engine_api::World& world);

engine_api::CommandResult fire_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult reload_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_ammo_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_hits_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_rockets_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_projectile_launcher
