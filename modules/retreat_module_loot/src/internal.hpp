// What the loot's source files share. Not public.
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_loot {

// The highest count of pickups this machine saw, per player entity name.
struct HeardPickups {  // NOLINT(bugprone-exception-escape): MSVC's std::map allocates when moved
    // By Entity::bits; never shrunk, so a player missing for a tick is not forgotten.
    std::map<std::uint32_t, std::uint32_t> by_entity;
};

// Makes every drop's name unique for the whole session.
struct DropCounter {
    std::uint32_t next = 0;
};

void attach_records(engine_api::World& world);
void place_spot_pickups(engine_api::World& world);
void advance_timers(engine_api::World& world);
void take_pickups(engine_api::World& world);
void play_pickup_sounds(engine_api::World& world);
void drop_lost_items(engine_api::World& world);
void reset_on_restart(engine_api::World& world);
void dress_pickups(engine_api::World& world);

engine_api::CommandResult assert_available_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_drops_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_loot
