// The command handlers (commands.cpp and commands_looks.cpp), registered by `install_monsters`.
#pragma once

#include "retreat_engine_api/command_registry.hpp"

namespace retreat::modules_monsters {

using engine_api::CommandArgs;
using engine_api::CommandResult;
using engine_api::World;

// Spots and counts (commands.cpp).
CommandResult kill_all_command(World& world, const CommandArgs& args);
CommandResult respawn_now_command(World& world, const CommandArgs& args);
CommandResult assert_count_command(World& world, const CommandArgs& args);
CommandResult assert_alive_command(World& world, const CommandArgs& args);
CommandResult assert_dead_command(World& world, const CommandArgs& args);
CommandResult assert_mode_command(World& world, const CommandArgs& args);
CommandResult assert_seen_command(World& world, const CommandArgs& args);
CommandResult special_cooldown_command(World& world, const CommandArgs& args);
// What the server decided (commands.cpp).
CommandResult assert_bite_command(World& world, const CommandArgs& args);
CommandResult assert_release_command(World& world, const CommandArgs& args);
CommandResult assert_releases_command(World& world, const CommandArgs& args);
CommandResult assert_relocated_command(World& world, const CommandArgs& args);
CommandResult assert_special_command(World& world, const CommandArgs& args);
CommandResult assert_intangible_command(World& world, const CommandArgs& args);
CommandResult assert_projectiles_command(World& world, const CommandArgs& args);
// What this machine draws (commands_looks.cpp).
CommandResult freeze_command(World& world, const CommandArgs& args);
CommandResult pose_command(World& world, const CommandArgs& args);
CommandResult assert_clip_command(World& world, const CommandArgs& args);
CommandResult assert_glow_command(World& world, const CommandArgs& args);
CommandResult assert_body_command(World& world, const CommandArgs& args);
CommandResult assert_telegraph_command(World& world, const CommandArgs& args);
CommandResult assert_fragments_command(World& world, const CommandArgs& args);
CommandResult assert_mark_command(World& world, const CommandArgs& args);
CommandResult assert_marks_command(World& world, const CommandArgs& args);
CommandResult assert_rocks_command(World& world, const CommandArgs& args);
CommandResult assert_dust_command(World& world, const CommandArgs& args);
CommandResult assert_crystals_command(World& world, const CommandArgs& args);
CommandResult assert_shockwave_command(World& world, const CommandArgs& args);

}  // namespace retreat::modules_monsters
