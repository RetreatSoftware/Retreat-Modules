// Hits, blocks and deaths, heard from where they happen (crawler phase 6, decided 2026-11-28).
//
// Hits are decided only where the game is decided, so every machine hears them from the synced CombatSoundCounts of
// the entity concerned (CLAUDE.md "Sounds"): the counts rise when a hit is judged, the ids are
// `<what>/<entity name>/<count>`, so a replay or a correction never repeats a sound.
//
// Deaths: the dead leave the place of death in the tick they die: the `monsters` module retires a dead monster, and
// `death_return` sends a dead player home (its new area changes its interest zone), so a count on the victim may never
// reach the clients that saw the death. A death with a killer is therefore heard from the **killer** (`kills`, the
// place in `last_kill_at`); a player victim also counts its own death (`deaths`, the place in `last_death_at`), which
// its own machine plays everywhere (no place: its camera leaves with the body), and the killer's count skips that
// machine (`last_kill_victim`). A death without a killer is heard from the victim's count everywhere it arrives
// (`last_death_heard_by_all`). Limit: a monster killed by the world, or a player killed by the world, may be heard only
// where the game is decided and by that player.
//
// Ids are `<what>/<entity name>/<count>`; a new entity with an old name (a monster that came back) starts at 1 again,
// which is fine while it comes back later than the engine's 16 s memory of ids.
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_crawler_health {

// On every entity that can be hit (shared, given where the game is decided before its first hit): how many judged
// hits it took, blocked, and the deaths and kills that are heard from it.
struct CombatSoundCounts {
    // Hits that took hit points without killing.
    std::uint32_t hits = 0;
    // Hits a raised guard stopped.
    std::uint32_t blocks = 0;
    // Its own deaths (players, and anything killed without a killer).
    std::uint32_t deaths = 0;
    // Where its last death happened.
    gameplay_api::Vec3 last_death_at{};
    // Whether every machine plays its last death (no killer carried it); else only its own player.
    bool last_death_heard_by_all = false;
    // What it killed.
    std::uint32_t kills = 0;
    // Where its last kill happened.
    gameplay_api::Vec3 last_kill_at{};
    // The player id of its last victim, if a player: that machine hears its own death instead.
    std::optional<std::uint32_t> last_kill_victim{};

    static constexpr engine_api::NetStateInfo net{.id = "crawler_health.sound_counts"};
    static void net_fields(auto& self, auto&& field) {
        field("hits", self.hits);
        field("blocks", self.blocks);
        field("deaths", self.deaths);
        field("last_death_at", self.last_death_at);
        field("last_death_heard_by_all", self.last_death_heard_by_all);
        field("kills", self.kills);
        field("last_kill_at", self.last_kill_at);
        field("last_kill_victim", self.last_kill_victim);
    }
    [[nodiscard]] bool operator==(const CombatSoundCounts&) const = default;
};

}  // namespace retreat::modules_crawler_health
