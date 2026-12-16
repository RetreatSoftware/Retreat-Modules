// The module's own state: server-only components and resources, and the shared mark (Rust `Brain`, `AreaGrids`,
// `SpotLives`, `Strength`, `Dying`, `DropAge`, `DamageTally`, `MonsterMark`).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_nav/nav_grid.hpp"
#include "retreat_module_monsters/attacks.hpp"

namespace retreat::modules_monsters {

// A monster's memory on the authoritative machine (not shared: clients never think for it).
struct Brain {
    std::uint32_t timer = 0;
    Vec3 home{};
    std::vector<Vec3> path{};
    std::optional<Vec3> path_goal{};
    std::uint32_t repath_ticks = 0;
    // Ticks since its current (or last) wind-up began.
    std::uint32_t windup_age = 0;
    // The wind-up ages at which its hits landed since that wind-up began (`assert.monster_bite`).
    std::vector<std::uint32_t> bite_hits{};
    // The wind-up ages at which its projectiles left since that wind-up began (`assert.monster_release`).
    std::vector<std::uint32_t> releases{};
    // Ticks until an area kind may burst again.
    std::uint32_t cooldown = 0;
    // Ticks until each of its specials may start again, in the order of MonsterKind::specials (missing entries: ready).
    std::vector<std::uint32_t> special_cooldowns{};
    // Ticks until any special may start again.
    std::uint32_t special_gap = 0;
    // The spots its current special marked, until its last damage; empty otherwise.
    std::vector<Vec3> marks{};
    // Who the current special has hurt (each at most once per special).
    std::vector<engine_api::Entity> special_struck{};
    // The wind-up age at which its last special moved it to the mark, and its feet there (`assert.monster_relocated`).
    std::optional<std::pair<std::uint32_t, Vec3>> relocated{};
};

// The marks of a running special, shared so every machine draws them (net id `monsters.mark`).
struct MonsterMark {
    std::vector<Vec3> spots;

    static constexpr engine_api::NetStateInfo net{.id = "monsters.mark"};
    static void net_fields(auto& self, auto&& field) {
        field("spots", self.spots);
    }
    [[nodiscard]] bool operator==(const MonsterMark&) const = default;
};

// One navigation grid per area that has monster spots, built once from the map's boxes. A resource.
struct AreaGrids {  // NOLINT(bugprone-exception-escape): the implicit destructor of a std::map member cannot throw in
                    // practice.
    bool built = false;
    std::map<std::string, engine_nav::NavGrid> grids{};
};

// One spot's monster (authoritative machine only).
struct SpotLife {
    // Lives so far (names and drops are numbered by it).
    std::uint32_t lives = 0;
    // The living monster's entity name.
    std::optional<std::string> alive{};
    // Ticks until the next one appears.
    std::uint32_t respawn_ticks = 0;
    // A defeated boss: nothing appears until its dungeon is reset.
    bool waits_for_reset = false;
};

// Every spot's monster, by spot name. A resource.
struct SpotLives {  // NOLINT(bugprone-exception-escape): the implicit destructor of a std::map member cannot throw in
                    // practice.
    std::map<std::string, SpotLife> lives{};
};

// On a monster (authoritative machine only): how many times stronger than its kind it is.
struct Strength {
    float value = 1.0F;
};

// On a dead monster: ticks its body stays before it goes.
struct Dying {
    std::uint32_t ticks = 0;
};

// On a drop: ticks until it goes.
struct DropAge {
    std::uint32_t ticks = 0;
};

// On a monster: the damage each attacker (by entity name) dealt to it since it last went home and healed.
struct DamageTally {  // NOLINT(bugprone-exception-escape): the implicit destructor of a std::map member cannot throw in
                      // practice.
    std::map<std::string, std::uint32_t> dealt{};
};

// Local, render only: marks a mark's drawn part and the monster it belongs to.
struct MonsterMarkOf {
    engine_api::Entity monster{};
};
struct MonsterTelegraphOf {
    engine_api::Entity monster{};
};
// A flying fragment of a burst (local, render only).
struct BurstFragment {
    engine_api::Entity monster{};
    Vec3 velocity{};
    float seconds_left = 0.0F;
};
struct MonsterMarkCircle {};
struct MonsterRock {};
struct MonsterDust {};
struct MonsterCrystal {};
struct MonsterShockwaveRing {};

}  // namespace retreat::modules_monsters
