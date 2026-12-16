// The C++ lists of the gate list (`all.mjs`): what a C++ task adds to. In their own file so that adding a library
// is not a Rust input (the engine's `scripts/checks/rust_inputs.mjs`).

import { readdirSync } from "node:fs";
import { dirname } from "node:path";
import { fileURLToPath } from "node:url";

/** Module preview scripts (`scripts/verify/cpp_module_*.cmds`): found by glob, so a module task adds only its own files. */
export const CPP_VERIFY_SCRIPTS = readdirSync(dirname(fileURLToPath(import.meta.url)))
  .filter((name) => name.startsWith("cpp_module_") && name.endsWith(".cmds"))
  .map((name) => name.slice(0, -".cmds".length))
  .sort();

/** C++ simulation code: it may not call libm (gate `cpp_libm`). A new library that runs in the simulation is added here. */
export const CPP_SIMULATION_FOLDERS = [
  "modules/retreat_combat_kit",
  "modules/retreat_gameplay_api",
  "modules/retreat_module_abilities",
  "modules/retreat_module_account",
  "modules/retreat_module_arena",
  "modules/retreat_module_areas",
  "modules/retreat_module_entry_portals",
  "modules/retreat_module_dungeon_chests",
  "modules/retreat_module_extraction_portals",
  "modules/retreat_module_gates",
  "modules/retreat_module_hidden_doors",
  "modules/retreat_module_character_movement",
  "modules/retreat_module_chat",
  "modules/retreat_module_crawler_health",
  "modules/retreat_module_death_return",
  "modules/retreat_module_health",
  "modules/retreat_module_inventory",
  "modules/retreat_module_loot",
  "modules/retreat_module_direct_trade",
  "modules/retreat_module_market",
  "modules/retreat_module_npc_vendor",
  "modules/retreat_module_match",
  "modules/retreat_module_match_rewards",
  "modules/retreat_module_monsters",
  "modules/retreat_module_melee",
  "modules/retreat_module_orbit_camera",
  "modules/retreat_module_party",
  "modules/retreat_module_player_spawn",
  "modules/retreat_module_players",
  "modules/retreat_module_progression",
  "modules/retreat_module_projectile_launcher",
  "modules/retreat_module_rifle",
  "modules/retreat_module_pvp_rules",
  "modules/retreat_module_ranged",
  "modules/retreat_module_spawner",
  "modules/retreat_module_vitals",
  "modules/retreat_module_world_loot",
  "modules/retreat_weapon_kit",
];

/** C++ paths where a change can alter simulation bits: the release tests then run at low risk (`cppGates`). */
export const CPP_SIMULATION_MATH = ["modules/**"];
