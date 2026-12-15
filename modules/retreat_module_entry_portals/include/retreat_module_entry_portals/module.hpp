// Entry portals (crawler plan phase 4; the bible's entry rules). Port of the Rust `retreat_module_entry_portals`.
//
// - City portals: static ones (map data: the contract's EntryPortalSpots, each leading to one dungeon area) and the
//   open gates (the contract's EntryGate entities of the `gates` module; portal_place.cpp): both are entered the same
//   way. Standing in one shows the "Portal" panel; its button, key F (`portal.interact`) or `portal.enter` (player
//   requests routed to the server) channels the trip for EntryPortalsConfig::enter_seconds (2 s, placeholder) with a
//   progress bar (the contract's Channel, drawn by `crawler_hud`), and the character enters when it completes. Moving,
//   being hit, attacking, dying or pressing again cancels it with no effect (channel.cpp). Leaving by the entrance is
//   channeled the same way (leave_seconds); it may start only while the way out is open, and completes even if the way
//   out closes meanwhile. A channel of 0 seconds is an instant trip.
// - Entry is free (decided with the user 2026-11-28); only the dungeon's maximum entry level
// (AreaRules::max_entry_level)
//   refuses a character above it. Underleveled entry is allowed. A refusal is the player's notice (PortalNotice, shown
//   at the top center while the character stands in the portal), never a command error. Notices and announcements are
//   short (they must fit the HUD's text box, hud_text_width, or they run over the corner panels).
// - Fixed entrance: each dungeon has one permanent entrance portal (the contract's DungeonEntrances, map data), an
//   entity `entrance_<name>` with the contract's MapMarker sent to the whole dungeon (NetZoneWide), so every minimap
//   there shows it. Everyone entering arrives there. Each arrival is announced to everyone in the dungeon (an
//   Announcement entity `arrival_<n>` at the entrance, zone-wide, for announcement_seconds).
// - The way out: the entrance takes a character back to the city (`portal.leave`, the "Entrance" panel while standing
// in
//   it) only right after its own arrival: for way_out_seconds (WayOut, counted on every machine).
// - Protection: the arriving character gets the contract's Protection for protection_seconds (the bible's 4 s): no hit
//   lands on it (`crawler_health`). It ends at once when the character attacks (the contract's AttackStarted). Counted
//   on every machine (shared state).
// - Sound: portal_sound (default empty: silent), heard where the character arrives when its synced PortalTrips rises.
//
// Commands: `portal.enter`, `portal.leave`, `portal.interact` (key F), `assert.protected <entity>`,
// `assert.unprotected <entity>`, `assert.way_out <entity> <yes|no>`, `assert.entrance_portals <count>`,
// `assert.portal_notice <text...>` (this machine's player).
//
// Differences from the Rust module (C++ has no change detection): the looks of city portals are remade when the map's
// EntryPortalSpots differ from the ones last drawn, and an entrance marker is dressed once (the module's tags).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_module_entry_portals/components.hpp"
#include "retreat_module_entry_portals/config.hpp"

namespace retreat::modules_entry_portals {

// The text everyone in the dungeon reads when someone arrives (short: it must fit the HUD's text box).
inline constexpr std::string_view arrival_text = "Someone arrived at the entrance";

// The panels and the notice widget, by id.
inline constexpr std::string_view portal_panel = "entry_portal";
inline constexpr std::string_view exit_panel = "entrance_exit";
inline constexpr std::string_view notice_widget = "entry_portal_notice";

// The entity name of a dungeon entrance: `entrance_<name>`.
[[nodiscard]] std::string entrance_entity_name(const gameplay_api::DungeonEntrance& entrance);

// Whether a character of `level` may enter an area allowing at most `max_entry_level` (the bible: too-high characters
// cannot enter lower tiers, underleveled entry is allowed). Pure.
[[nodiscard]] bool may_enter(std::uint32_t level, std::optional<std::uint32_t> max_entry_level);

// Adds entry portals. Insert an EntryPortalsConfig first to change the numbers (FatalError naming the field when it is
// invalid).
void install_entry_portals(engine_api::App& app);

}  // namespace retreat::modules_entry_portals
