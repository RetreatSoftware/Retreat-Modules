// Extraction portals (crawler plan phase 4; the bible: extraction portals appear at random places, have a lifetime and
// are not always present; reaching one returns the character and everything carried to the city). Port of the Rust
// `retreat_module_extraction_portals`.
//
// - Spots are map data (the contract's ExtractionSpots; a spot belongs to the area its feet are in).
// - Opening (where the game is decided): every check_seconds, each dungeon area with fewer than max_open_per_area open
//   portals opens one with a chance of open_chance_percent at a random free spot of that area (seeded dice), so
//   sometimes there is none. A portal is an entity `extraction_<n>` with ExtractionPortal (shared) and the contract's
//   MapMarker; it closes after lifetime_seconds.
// - Everyone in the dungeon is told (decided with the user 2026-11-28): a portal is sent to every client in its dungeon
//   however far (NetZoneWide), so every minimap there shows it, with an announcement. `announced` off would leave
//   portals to be found by exploring (only those near receive them).
// - Using one (the user's reference World_Interactions_Reference.md, 2026-12-02): a living character within the
//   portal's reach presses F (`extraction.use`, or the "Extraction" panel's button) and channels for channel_seconds
//   (4 s, placeholder) with a progress bar (the contract's Channel, drawn by `crawler_hud`); on completion it is sent
//   to the city's arrival point (`city_arrival`), carrying everything it carries (its containers are its own and stay
//   saved; nothing moves). Moving, being hit, attacking, dying, pressing again or the portal closing cancels it with no
//   effect (channel.cpp). Merely walking into the portal no longer extracts.
// - The boss's portal (GDD sections 3 and 10): when a dungeon's boss dies (the contract's BossDefeated), a portal
//   `extraction_<n>` (spot `boss_<area>`) opens where it fell, seen by the whole dungeon but without an announcement of
//   its own (the clear's owner announces it: `gates`), for boss_portal_seconds. It does not count against the chance
//   portals of the area.
// - A reset dungeon (the contract's DungeonReset, its gate closed): every portal open in that area closes.
// - Sound (crawler phase 6): extraction_sound (default empty: silent), heard where the character arrives in the city
//   when its synced Extractions rises (in practice by the traveller: see sounds.cpp).
//
// Commands: `extraction.use` (key F; a player request), `extraction.open_now <spot>` (opens one at once, for scripts
// and the server; not from clients), `extraction.open_only <spot>` (the same, but first closes every other open portal
// of the map and keeps one already open at that spot: a scripted scene on a real-time server, where a portal opened by
// chance would add a second or take the spot; crawler phase 6), `assert.extraction_portals <count>` (portals this
// machine sees).
//
// Differences from the Rust module (C++ has no change detection): a portal is dressed once (the module's tag).
#pragma once

#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_module_extraction_portals/components.hpp"
#include "retreat_module_extraction_portals/config.hpp"

namespace retreat::modules_extraction_portals {

// The panel of the F button, by id.
inline constexpr std::string_view extraction_panel = "extraction_portal";

// An open portal: its entity, state and position.
struct OpenPortal {
    engine_api::Entity entity{};
    ExtractionPortal portal{};
    gameplay_api::Vec3 at{};
};

// The open portals, in entity-name order (retired and removed ones left out).
[[nodiscard]] std::vector<OpenPortal> open_portals(engine_api::World& world);

// One check of the module (the system `extraction_portals.open_by_chance`): counts a tick and, every check_seconds,
// rolls each dungeon area for a portal. Exposed so the golden test of the Rust dice can call it without a schedule.
void open_by_chance(engine_api::World& world);

// Installs the module (the manifest's `plugin`).
void install_extraction_portals(engine_api::App& app);

}  // namespace retreat::modules_extraction_portals
