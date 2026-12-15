// The module's systems and command handlers, shared by its source files.
#pragma once

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_areas {

// A body whose map zone was looked at (zones.cpp). Never removed: a map piece does not change place.
struct MapPieceChecked {};

// module.cpp
void keep_characters_in_areas(engine_api::World& world);

// interest.cpp
void zone_everything(engine_api::World& world);
void show_travel_panel(engine_api::World& world);

// zones.cpp
void tag_map_pieces(engine_api::World& world);
void decide_map_zones(engine_api::World& world);

// art.cpp
void decide_art_zones(engine_api::World& world);

// hud.cpp
void show_area_name(engine_api::World& world);

// commands.cpp
engine_api::CommandResult move_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult list_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_area_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult travel_test_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_areas
