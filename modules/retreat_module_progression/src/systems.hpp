// The module's systems and command handlers, shared by its source files.
#pragma once

#include <string_view>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_progression {

inline constexpr std::string_view test_panel = "progression_test";
inline constexpr std::string_view class_panel = "progression_class";

// Loading, experience, stats and saving, where the game is decided (systems.cpp).
void attach_progress(engine_api::World& world);
void award_xp(engine_api::World& world);
void derive_all(engine_api::World& world);
void save_changed(engine_api::World& world);
// A level up, heard (sounds.cpp).
void play_level_sounds(engine_api::World& world);
// What this machine shows (ui.cpp).
void show_readouts(engine_api::World& world);
void show_panels(engine_api::World& world);
// Commands (commands.cpp).
engine_api::CommandResult choose_class_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult test_xp_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_progress_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_class_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_stats_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_knows_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_progression
