// The C++ lists of the gate list (`all.mjs`): what a C++ task adds to. In their own file so that adding a library
// is not a Rust input (the engine's `scripts/checks/rust_inputs.mjs`).

/** C++ simulation code: it may not call libm (gate `cpp_libm`). A new library that runs in the simulation is added here. */
export const CPP_SIMULATION_FOLDERS = [
  "modules/retreat_combat_kit",
  "modules/retreat_gameplay_api",
  "modules/retreat_module_character_movement",
  "modules/retreat_module_health",
  "modules/retreat_module_player_spawn",
  "modules/retreat_weapon_kit",
];

/** C++ paths where a change can alter simulation bits: the release tests then run at low risk (`cppGates`). */
export const CPP_SIMULATION_MATH = ["modules/**"];
