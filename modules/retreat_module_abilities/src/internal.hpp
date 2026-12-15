// The module's systems and command handlers, shared by its source files.
#pragma once

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_module_abilities/module.hpp"

namespace retreat::modules_abilities {

// How far above the body's middle a bolt leaves.
inline constexpr float cast_height = 0.3F;

void attach_state(engine_api::World& world);
void advance_timers(engine_api::World& world);
void cast_pending_effects(engine_api::World& world);
void cancel_casts_of_the_hurt(engine_api::World& world);
void show_readout(engine_api::World& world);
void dress_bolts(engine_api::World& world);

engine_api::CommandResult cast_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult slot_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_casts_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_buff_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_abilities
