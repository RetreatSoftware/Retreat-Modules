// Gates (port of `gate.rs`): portals into dungeons that appear in the city, are ranked E to S, and close after their
// dungeon is cleared or after their lifetime. They replace the fixed city portal; a game may still use static
// EntryPortalSpots.
//
//   GateRank (value)                               the game's data and the gates module   gates, HUD
//   EntryGate (shared, with the engine's NetPose)  gates (one per open gate)              entry portals, gate looks
//   BossDefeated (message, gameplay.rewards)       monsters (a boss died)                 gates, extraction portals
//   DungeonReset (message, written in gameplay.act) gates (a gate closed)                 monsters, chests,
//                                                  extraction portals, corpse loot (read in gameplay.drops or later)
//
// Fixed dungeon slots: every dungeon a gate can lead to is an area of the map, prepared in advance (one per slot, each
// with a rank). A gate takes a free slot; when it closes, its area is reset (DungeonReset) for the next gate.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string_view>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// A gate's rank, from very easy (E) to catastrophic (S). The rank of the dungeon a gate leads to sets its monsters'
// strength (the area's tier is gate_rank_index + 1).
enum class GateRank : std::uint8_t { E, D, C, B, A, S };

// Every rank, weakest first.
inline constexpr std::array<GateRank, 6> all_gate_ranks = {GateRank::E, GateRank::D, GateRank::C,
                                                           GateRank::B, GateRank::A, GateRank::S};

// 0 for E up to 5 for S.
[[nodiscard]] inline std::size_t gate_rank_index(GateRank rank) {
    return static_cast<std::size_t>(rank);
}
// The letter players see (`E`).
[[nodiscard]] std::string_view gate_rank_letter(GateRank rank);
// The rank written as its letter (either case).
[[nodiscard]] std::optional<GateRank> parse_gate_rank(std::string_view text);
// The rank one weaker (empty for E).
[[nodiscard]] std::optional<GateRank> weaker_gate_rank(GateRank rank);

// An open gate (shared, on an entity `gate_<n>` with the engine's NetPose at its feet): the dungeon area it leads to,
// the rank players see (not always the true one: the true rank is the server's secret), how near a character's feet
// must be to use it, and whether its boss is defeated.
struct EntryGate {
    AreaId dungeon{};
    GateRank shown_rank = GateRank::E;
    float reach = 0.0F;
    bool cleared = false;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.entry_gate"};
    static void net_fields(auto& self, auto&& field) {
        field("dungeon", self.dungeon);
        field("shown_rank", self.shown_rank);
        field("reach", self.reach);
        field("cleared", self.cleared);
    }
    [[nodiscard]] bool operator==(const EntryGate&) const = default;
};

// "A boss died" (message): the area it died in and where its feet were. Written by the monsters module in
// gameplay.rewards, read in gameplay.drops.
struct BossDefeated {
    AreaId area{};
    Vec3 feet{};
};

// "This dungeon area starts over" (message): its gate closed and everyone was sent out. Every module that keeps state
// in a dungeon puts it back as new. Written in gameplay.act, read in gameplay.drops or later.
struct DungeonReset {
    AreaId area{};
};

// The dungeon areas a gate can lead to that have no open gate now (nobody can reach them, so nothing lives there). Kept
// by the gates module (gameplay.drops); the monsters module spawns nothing in them. Empty in a game without gates:
// every area is open. A resource.
struct ClosedDungeons {  // NOLINT(bugprone-exception-escape): an implicit container move may allocate
    std::set<AreaId> areas{};

    // Whether `area` is a dungeon with no gate open.
    [[nodiscard]] bool is_closed(const AreaId& area) const {
        return areas.contains(area);
    }
};

}  // namespace retreat::gameplay_api
