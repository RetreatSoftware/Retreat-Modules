// Gates (Dungeon-Crawler GDD section 3, decided with the user 2026-12-02; they replace the fixed city portal): portals
// into dungeons that appear in the city, are ranked E to S and close after a while. Port of the Rust
// `retreat_module_gates`.
//
// - Dungeon slots (decided with the user 2026-12-02: fixed slots): every dungeon a gate can lead to is an area of the
//   map prepared in advance, listed in GatesConfig::slots with its true rank (the testbed: two per rank, so at most 12
//   gates). A gate takes a free slot; one slot has at most one gate.
// - Spawning (where the game is decided): every spawn_every_seconds (the GDD's 5 min) a gate appears, if a slot and a
//   spot are free, at a random free public spot of the city (GatesConfig::spots) leading to a random free slot (seeded
//   dice). first_gate opens one gate at once when the map is loaded (the clock starts then). A gate is an entity
//   `gate_<n>` with the contract's EntryGate (shared, with NetPose), which `entry_portals` lets characters enter like a
//   city portal.
// - Rank: each rank has its own portal color (rank_colors) and shows as text ("Rank C gate") while this machine's
//   character is within rank_text_metres. The shown rank is not always right: one gate in misjudge_one_in (10) is
//   really one rank stronger than shown (an E gate is always right). The true rank stays on the server (GateLife).
// - Clearing: a dungeon is cleared when its boss dies (the contract's BossDefeated). The gate is marked cleared,
//   everyone in the dungeon is told (an announcement), and it closes close_after_clear_seconds later (never later than
//   its lifetime). The extraction portal near the boss is `extraction_portals`' (same message).
// - Lifetime: a gate whose boss is not defeated closes after lifetime_seconds (2 h).
// - Closing: every character still in the dungeon (lingering bodies too) is sent to the city's arrival point with
//   everything it carries, the gate leaves and the contract's DungeonReset tells the other modules to put the dungeon
//   back as new for the next gate.
// - Closed dungeons: the contract's ClosedDungeons lists every slot with no open gate (published in gameplay.drops).
//
// Commands: `gates.open <dungeon> <spot> [shown rank]` and `gates.close <dungeon>` (where the game is decided),
// `gates.spawn_now` (the next spawn check in this tick), `assert.gates <count>` (gates this machine sees),
// `assert.gate <dungeon> <open|cleared|closed>`, `assert.gate_rank_text <text...|none>` (this machine's rank text).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/gate.hpp"

namespace retreat::modules_gates {

using coresdk_math::Vec3;

// A dungeon a gate can lead to (game data): an area of the map and its true rank.
struct GateSlot {
    gameplay_api::AreaId dungeon;
    gameplay_api::GateRank rank = gameplay_api::GateRank::E;
    [[nodiscard]] bool operator==(const GateSlot&) const = default;
};

// A public place of the city where a gate may appear (game data).
struct GateSpot {
    // Unique; lowercase, digits and `_`.
    std::string name;
    // Where the gate stands (feet height).
    Vec3 feet{};
    [[nodiscard]] bool operator==(const GateSpot&) const = default;
};

// A game's first gate: (dungeon, spot).
struct FirstGate {
    std::string dungeon;
    std::string spot;
    [[nodiscard]] bool operator==(const FirstGate&) const = default;
};

// Gate data and placeholder numbers (insert before installing the module to change).
struct GatesConfig {
    std::vector<GateSlot> slots;
    std::vector<GateSpot> spots;
    // How often a gate may appear (the GDD's 5 min).
    float spawn_every_seconds = 300.0F;
    // A gate opened as soon as the map is loaded, shown at its true rank. Empty: the first gate comes after
    // spawn_every_seconds.
    std::optional<FirstGate> first_gate{};
    // How long a gate whose boss is not defeated stays open (2 h).
    float lifetime_seconds = 7200.0F;
    // How long a gate stays open after its boss is defeated (10 min).
    float close_after_clear_seconds = 600.0F;
    // One gate in this many shows one rank weaker than it is (0: never).
    std::uint32_t misjudge_one_in = 10;
    // How near a character's feet must be to enter (horizontal metres).
    float reach = 2.0F;
    // The rank shows as text while this machine's character is this near (metres).
    float rank_text_metres = 8.0F;
    // How long the "boss defeated" announcement shows in the dungeon.
    float announcement_seconds = 20.0F;
    // The portal color of each rank, E first (sRGB; grey, green, blue, purple, orange, red).
    std::array<Vec3, 6> rank_colors{Vec3{0.6F, 0.6F, 0.62F},   Vec3{0.2F, 0.85F, 0.3F}, Vec3{0.2F, 0.45F, 1.0F},
                                    Vec3{0.65F, 0.25F, 0.95F}, Vec3{1.0F, 0.55F, 0.1F}, Vec3{1.0F, 0.12F, 0.1F}};

    // The slot of `dungeon` / the spot called `name`, nullptr when unknown.
    [[nodiscard]] const GateSlot* slot(std::string_view dungeon) const;
    [[nodiscard]] const GateSpot* spot(std::string_view name) const;
    // Every problem of the data (empty when valid), each saying what to fix.
    [[nodiscard]] std::vector<std::string> problems() const;
    [[nodiscard]] bool operator==(const GatesConfig&) const = default;
};

// On a gate (where the game is decided only, never sent): its secrets and its clock.
struct GateLife {
    gameplay_api::AreaId dungeon{};
    std::string spot{};
    gameplay_api::GateRank true_rank = gameplay_api::GateRank::E;
    // Ticks until it closes.
    std::uint32_t ticks_left = 0;
    [[nodiscard]] bool operator==(const GateLife&) const = default;
};

// An open gate: its entity and life.
struct OpenGate {
    engine_api::Entity entity{};
    GateLife life{};
};

// A gate as a player sees it: where it stands and what it shows.
struct SeenGate {
    Vec3 at{};
    gameplay_api::EntryGate gate{};
};

// The entity name of the `number`-th gate: `gate_<number>`.
[[nodiscard]] std::string gate_entity_name(std::uint64_t number);
// The open gates, in entity-name order (retired and removed ones left out).
[[nodiscard]] std::vector<OpenGate> open_gates(engine_api::World& world);
// The rank a gate of `true_rank` shows: one weaker when it is misjudged (an E gate cannot be). Pure.
[[nodiscard]] gameplay_api::GateRank shown_rank(gameplay_api::GateRank true_rank, bool misjudged);
// The text a character near a gate reads (short: it must fit the HUD's text box). Pure.
[[nodiscard]] std::string rank_text(gameplay_api::GateRank shown, bool cleared);
// The clear announcement's text. Pure.
[[nodiscard]] std::string clear_text(std::uint32_t minutes);
// Every slot's dungeon that is not in `open`. Pure.
[[nodiscard]] std::set<gameplay_api::AreaId> closed_slots(std::span<const GateSlot> slots,
                                                          std::span<const gameplay_api::AreaId> open);
// The text of the gate nearest to `feet` within `metres` (horizontal), if any. Pure.
[[nodiscard]] std::optional<std::string> nearest_gate_text(Vec3 feet, float metres, std::span<const SeenGate> gates);

// One spawn check (run by the module's clock and `gates.spawn_now`): a random free slot behind a random free spot,
// misjudged by chance. Public so the golden test of the Rust dice can call it without a schedule.
void spawn_one(engine_api::World& world);

// Installs the module (the manifest's `plugin`). Throws FatalError on an invalid GatesConfig.
void install_gates(engine_api::App& app);

}  // namespace retreat::modules_gates
