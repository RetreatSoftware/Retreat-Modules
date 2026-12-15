// The module's systems and command handlers, shared by its source files.
#pragma once

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_health {

// "This player dies now", whatever its health or protection (`health.kill`, falling out). Module-local message.
struct KillRequested {
    gameplay_api::PlayerId player;
};

// Timers and protection (respawn.cpp).
void advance_timers(engine_api::World& world);
void attach_health(engine_api::World& world);
void end_protection_on_fire(engine_api::World& world);
void respawn_all_on_restart(engine_api::World& world);
// Losing hit points and dying (damage.cpp).
void apply_heals(engine_api::World& world);
void request_fall_outs(engine_api::World& world);
void apply_kills(engine_api::World& world);
void apply_damage(engine_api::World& world);
// Death and respawn, heard (sounds.cpp).
void count_lives(engine_api::World& world);
void play_life_sounds(engine_api::World& world);
// Commands, and the dummies only they make (commands.cpp).
engine_api::CommandResult add_dummy_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult damage_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult kill_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_health_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_dead_command(engine_api::World& world, const engine_api::CommandArgs& args);
void move_dummies_to_spawn(engine_api::World& world);

}  // namespace retreat::modules_health
