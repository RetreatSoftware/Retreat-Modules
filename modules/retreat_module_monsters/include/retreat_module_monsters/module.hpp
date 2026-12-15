// Monsters: server-driven enemies at map spots. They notice, chase, attack (melee, ranged, area, committed strikes and
// sweeps, specials on marked spots), go home, die, give experience and loot, and come back; every machine draws and
// hears them from the shared `Monster` state. The rules are in `docs/modules/monsters.md`; the numbers in
// `MonstersConfig` (game data: the kinds).
#pragma once

#include "retreat_engine_api/app.hpp"
#include "retreat_module_monsters/config.hpp"
#include "retreat_module_monsters/monster.hpp"
#include "retreat_module_monsters/state.hpp"

namespace retreat::modules_monsters {

// Adds the monsters and their commands. Insert a MonstersConfig first to give the kinds (FatalError naming every problem
// when it is invalid).
void install_monsters(engine_api::App& app);

}  // namespace retreat::modules_monsters
