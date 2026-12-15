// Death return (crawler plan phase 4; decided with the user 2026-11-27): the dead go **back to the city at once,
// carrying nothing**; the corpse stays in the dungeon (`corpse_loot`'s). Level, class, stats and abilities survive
// death (nothing here touches them).
//
// On the contract's CombatantDied of a body that plays a saved character (in the rewards set, where the game is
// decided): the body is sent to the home area's arrival point (city_arrival: the spawn point farthest from other
// characters) with send_character_to, and the contract's ReviveRequested asks the health module to bring it back with
// full health (in the respawned set). Taking what it carried is the corpse module's, in the same tick; without that
// module the character keeps its things.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_death_return {

void install_death_return(engine_api::App& app);

}  // namespace retreat::modules_death_return
