// The module's systems and command handlers, shared by its source files.
#pragma once

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_vitals {

// Pools for new playing characters, their maximums, regeneration (systems.cpp).
void attach_vitals(engine_api::World& world);
void follow_maximums(engine_api::World& world);
void regenerate_all(engine_api::World& world);
// The text line of this machine's pools (systems.cpp).
void show_readout(engine_api::World& world);
// Commands (commands.cpp).
engine_api::CommandResult set_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_vitals
