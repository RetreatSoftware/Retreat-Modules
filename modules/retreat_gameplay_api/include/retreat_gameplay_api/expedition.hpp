// The expedition (port of `expedition.rs`): entering a dungeon, arrival protection, extraction, death and its return,
// the disconnect linger, map markers and announcements.
//
//   EntryPortalSpots, DungeonEntrances, ExtractionSpots (map data)  the map module    portals, minimap
//   Protection (shared)             entry portals (on arrival; counted down, ended by attacking)  crawler_health, HUD
//   AttackStarted (message, written by command handlers before gameplay.act)  melee, ranged, abilities  entry portals
//   Lingering (shared)              player_spawn (a disconnected body left in a dangerous area)  HUD, visuals
//   MapMarker (shared, with the engine's NetPose)   entry portals, extraction portals, PvP rules  minimap
//   Announcement (shared, with NetPose)             entry portals                                 HUD
//   ReviveRequested (message, gameplay.rewards)     death return       crawler_health (in gameplay.respawned)
//   GameWorld (resource)            account (its world id)             modules that save per world (corpses)
//
// Helpers every module that moves a character between areas uses: city_arrival (where a character lands in the home
// area) and send_character_to (teleport, area and facing at once).
//
// Arrival: each dungeon has one fixed, permanent entrance portal (DungeonEntrances, map data) where every character
// entering it arrives.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::gameplay_api {

// A static portal of the city that takes a character into a dungeon (map data).
struct EntryPortalSpot {
    // Unique in the map; lowercase, digits and `_`.
    std::string name{};
    // Where it stands (feet height) and how near a character's feet must be to use it.
    Vec3 position{};
    float radius = 0.0F;
    // The dungeon area it leads to.
    AreaId dungeon{};
    [[nodiscard]] bool operator==(const EntryPortalSpot&) const = default;
};

// The loaded map's entry portals (a resource).
struct EntryPortalSpots {
    std::vector<EntryPortalSpot> spots{};

    // The portal whose reach holds `feet` (the nearest when several do); nullptr when none.
    [[nodiscard]] const EntryPortalSpot* near(Vec3 feet) const;
};

// The fixed, permanent entrance portal of a dungeon (map data): where every character entering the dungeon arrives
// (its feet and facing) and how near a character's feet must be to use it.
struct DungeonEntrance {
    // Unique in the map; lowercase, digits and `_`.
    std::string name{};
    Vec3 feet{};
    float yaw = 0.0F;
    float radius = 0.0F;
    [[nodiscard]] bool operator==(const DungeonEntrance&) const = default;
};

// The loaded map's dungeon entrances, at most one per area (a resource).
struct DungeonEntrances {
    std::vector<DungeonEntrance> entrances{};

    // The entrance lying in area `area`; nullptr when none.
    [[nodiscard]] const DungeonEntrance* of_area(const MapAreas& areas, const AreaId& area) const;
    // The entrance whose reach holds `feet`; nullptr when none.
    [[nodiscard]] const DungeonEntrance* near(Vec3 feet) const;
};

// A place of a dungeon where an extraction portal may open (map data; its area is the one its feet are in).
struct ExtractionSpot {
    // Unique in the map; lowercase, digits and `_`.
    std::string name{};
    Vec3 feet{};
    [[nodiscard]] bool operator==(const ExtractionSpot&) const = default;
};

// The loaded map's extraction spots (a resource).
struct ExtractionSpots {
    std::vector<ExtractionSpot> spots{};
};

// Arrival protection (shared, on a body): nothing hurts it for `ticks_left` more ticks. Ended at once when the
// protected character attacks.
struct Protection {
    std::uint32_t ticks_left = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.protection"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const Protection&) const = default;
};

// "This body started an attack or an ability" (message). Written by the attack command handlers (they run before the
// gameplay sets), read in gameplay.act or later in the same tick.
struct AttackStarted {
    engine_api::Entity attacker{};
};

// A body whose player disconnected outside a safe area (shared): it stays in the world, vulnerable, for `ticks_left`
// more ticks.
struct Lingering {
    std::uint32_t ticks_left = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.lingering"};
    static void net_fields(auto& self, auto&& field) {
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const Lingering&) const = default;
};

// What a map marker shows.
enum class MarkerKind : std::uint8_t {
    // A dungeon's fixed entrance portal.
    EntrancePortal,
    // An open extraction portal.
    ExtractionPortal,
    // Where a player who killed a player is (a brief, faint mark).
    KillReveal,
    // A member of this machine's character's party (each mark is private to the member who sees it).
    PartyMember
};

// A mark on the minimap (shared) at the entity's NetPose. The module that makes it owns its life.
struct MapMarker {
    MarkerKind kind = MarkerKind::EntrancePortal;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.map_marker"};
    static void net_fields(auto& self, auto&& field) {
        field("kind", self.kind);
    }
    [[nodiscard]] bool operator==(const MapMarker&) const = default;
};

// A message for everyone who receives the entity (shared; the engine sends it to the clients of its area).
// `ticks_left` counts down from `lifetime_ticks` on the machine that decides the game; the owner removes it. The
// newest announcement is the one with the least time gone (age_ticks), whatever its lifetime.
struct Announcement {
    std::string text{};
    std::uint32_t ticks_left = 0;
    // How long it is shown in all.
    std::uint32_t lifetime_ticks = 0;

    // A new announcement shown for `lifetime_ticks` (Rust's `Announcement::new`).
    [[nodiscard]] static Announcement create(std::string text, std::uint32_t lifetime_ticks);
    // Ticks since it was made (0: new).
    [[nodiscard]] std::uint32_t age_ticks() const {
        return lifetime_ticks > ticks_left ? lifetime_ticks - ticks_left : 0;
    }

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.announcement"};
    static void net_fields(auto& self, auto&& field) {
        field("text", self.text);
        field("ticks_left", self.ticks_left);
        field("lifetime_ticks", self.lifetime_ticks);
    }
    [[nodiscard]] bool operator==(const Announcement&) const = default;
};

// "Bring `target` back to life with full health" (message). Written by death return in gameplay.rewards; the health
// module acts on it in gameplay.respawned.
struct ReviveRequested {
    engine_api::Entity target{};
};

// The world (server) this app is, for records kept per world (`account` sets it from its config and `account.world`).
// Lowercase letters, digits, `_`, `-`. A resource.
struct GameWorld {
    std::string id = "default";
    [[nodiscard]] bool operator==(const GameWorld&) const = default;
};

// Where a character returning to the home area lands: the home area's spawn point farthest from the other characters
// (`except` is the returning one). Empty without a home area or points.
[[nodiscard]] std::optional<SpawnPoint> city_arrival(engine_api::World& world,
                                                     std::optional<engine_api::Entity> except);

// Puts `body` (alive) at `place`: a teleport (applied in the physics step), the area of the place at once and the
// place's facing. Adding components invalidates references into the World.
void send_character_to(engine_api::World& world, engine_api::Entity body, SpawnPoint place);

}  // namespace retreat::gameplay_api
