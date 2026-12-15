// What the inventory's source files share. Not public.
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_inventory {

// Whether the use button was down the tick before.
struct UseButton {
    bool was_down = false;
};

// The highest count of uses this machine saw, per player entity name.
struct HeardUses {  // NOLINT(bugprone-exception-escape): MSVC's std::map allocates when moved
    // By Entity::bits; never shrunk, so a player missing for a tick is not forgotten.
    std::map<std::uint32_t, std::uint32_t> by_entity;
};

void send_input(engine_api::World& world);
void attach_inventories(engine_api::World& world);
void apply_grants(engine_api::World& world);
void lose_on_death(engine_api::World& world);
void reset_on_restart(engine_api::World& world);
void reset_on_respawn(engine_api::World& world);
void play_use_sounds(engine_api::World& world);

engine_api::CommandResult grant_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult use_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_inventory
