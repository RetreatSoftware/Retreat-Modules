// What the rifle's source files share. Not public.
#pragma once

#include <cstdint>
#include <map>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/effect_time.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_rifle/state.hpp"
#include "retreat_weapon_kit/rules.hpp"
#include "retreat_weapon_kit/trigger.hpp"

namespace retreat::modules_rifle {

// What the trigger remembers from the tick before.
struct RifleTrigger {
    weapon_kit::TriggerMemory memory;
};

// The shot counts a client has seen of each player (not rolled back).
struct RifleSeenShots {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::map<std::uint32_t, std::uint32_t> counts;
};

[[nodiscard]] weapon_kit::WeaponTicks rifle_ticks(engine_api::World& world);

// Plays the flash, tracer and sound of `shot`.
void play_shot(engine_api::World& world, gameplay_api::PlayerId player, const RifleShot& shot,
               engine_api::EffectTime time);

void send_input(engine_api::World& world);
void attach_rifles(engine_api::World& world);
void advance_timers(engine_api::World& world);
void count_rifle_hits(engine_api::World& world);
void refill_respawned(engine_api::World& world);
void show_other_shots(engine_api::World& world);
void play_own_reload(engine_api::World& world);

engine_api::CommandResult fire_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult reload_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_ammo_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_hits_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_rifle
