// The module's systems and command handlers, shared by its source files.
#pragma once

#include <string_view>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"

namespace retreat::modules_crawler_health {

// The panel of the test heal (module.cpp registers it, readout.cpp shows it).
inline constexpr std::string_view test_panel = "crawler_health_test";

// Hit points, stun and judging hits (rules.cpp).
void attach_player_health(engine_api::World& world);
void follow_max_health(engine_api::World& world);
void count_down_hit_stun(engine_api::World& world);
void apply_hits(engine_api::World& world);
void revive_requested(engine_api::World& world);
// Recovery (recovery.cpp).
void recover(engine_api::World& world);
// Sounds (sounds.cpp).
void attach_sound_counts(engine_api::World& world);
void play_combat_sounds(engine_api::World& world);
// The readout and the test panel, on screen (readout.cpp).
void show_readout(engine_api::World& world);
void show_test_panel(engine_api::World& world);
// Commands (commands.cpp).
engine_api::CommandResult hurt_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult test_heal_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_health_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_health_below_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_dead_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_hit_stun_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_crawler_health
