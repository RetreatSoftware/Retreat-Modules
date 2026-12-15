// Minimap (crawler plan phase 4): the area this machine's character is in, drawn by the engine's HUD map
// (HudKind::map, widget `minimap`, bottom right). UI-drawn marks, no second camera. Render only: derived every frame
// from shared state, it never changes the game.
//
// - The map is the character's area (InArea, MapAreas), scaled the same way on both axes to fit the square
//   (map_point): north (-z) up, east (+x) right.
// - Walls are the map's fixed boxes inside the area whose top is at least MinimapConfig::wall_min_height above the
//   ground (floors are not drawn).
// - Marks, drawn in this order (the last on top): every entity with the contract's MapMarker that this machine
//   receives and that lies in the same area (by name), then the character itself (always the last marker, so it is
//   never hidden and scripts can find it). Marks: the dungeon's entrance and extraction portals (both sent to the
//   whole dungeon), kill reveals (small and faint: the bible's "briefly and subtly"). What reaches a machine is the
//   server's interest rule, so the minimap shows nothing it should not know. Party members (crawler phase 5): the
//   party module's PartyMember marks, each sent only to the member who sees it, in yellow.
// - Hidden while this machine plays no character, and while item windows are open (the engine's UiGrids shows any):
//   the windows take the middle of the screen down to the bottom HUD, and with the map there too they no longer fit
//   beside the top-right readouts; the map comes back when they close.
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_module_minimap/config.hpp"
#include "retreat_module_minimap/map.hpp"

namespace retreat::modules_minimap {

// The HUD widget of the minimap.
inline constexpr std::string_view minimap_widget = "minimap";

// Adds the minimap (FatalError naming the field when the config is invalid).
void install_minimap(engine_api::App& app);

}  // namespace retreat::modules_minimap
