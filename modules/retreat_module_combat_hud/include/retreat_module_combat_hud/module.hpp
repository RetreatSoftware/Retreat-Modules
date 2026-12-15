// Combat HUD of this machine's player (port of retreat_module_combat_hud/src/lib.rs): it reads the contract's state and
// changes only on-screen widgets. Each element needs its data, so it works with any of the other modules absent:
//
// | Widget | Shown when |
// |---|---|
// | `hud_crosshair` | the player carries a weapon and is alive |
// | `hud_ammo_<weapon>` | the same; one line for each weapon in Weapons, with its name and ammo |
// | `hud_hit` | for a moment after any weapon's hits_landed rises |
// | `hud_health` | the player has Health |
// | `hud_respawn` | the player has a RespawnTimer |
// | `hud_match_clock` | there is a match: time left, or the countdown to the next one |
// | `hud_match_banner` | the match is finished: the winner or a draw |
// | `hud_match_score_head`, `hud_match_score_row<n>` | the match is finished, or `hud_scoreboard` (Tab) is held or
//   `hud.scoreboard on`; one row per player, best first |
// | `hud_kill<n>` | for a while after a death appears in the KillLog |
//
// While the scoreboard is shown, the middle of the screen (crosshair, hit marker, respawn) is empty. What is shown is
// the pure hud_view, pickup_lines and match_view; where it goes is the engine's HUD layout. A server has no player and
// shows nothing. Names come from the contract's PlayerRoster (a scoreboard row, a result and a kill line are in the
// player's color, the killer's for a kill; every text but the hit marker has a panel). Visibility is checked with
// `assert.hud_shown`, text with `assert.hud_text` (runs of spaces count as one). Numbers: CombatHudConfig.
#pragma once

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_combat_hud {

// Adds the HUD. Insert a CombatHudConfig first to change the numbers.
void install_combat_hud(engine_api::App& app);

}  // namespace retreat::modules_combat_hud
