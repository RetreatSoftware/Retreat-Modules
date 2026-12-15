// PvP rules (port of `lib.rs`, crawler plan phase 4).
//
// Who may hurt whom is one rule for every module, so it lives in the contract (can_harm) and is applied by the module
// that judges hits (crawler_health): nobody is hurt in a safe area (the city), players hurt players only where the
// area allows PvP (the dungeons), monsters never hurt monsters, and no hit lands on a character with the contract's
// Protection (an arrival). No other penalty exists for killing a player.
//
// Kill reveal (this module; the bible: a player kill briefly and subtly reveals the killer on the minimap): on the
// contract's CombatantDied of a player whose killer is another player, where the game is decided, a mark
// `reveal_<n>` with the contract's MapMarker (kill reveal) appears at the killer and, with
// PvpRulesConfig::follow_killer, follows it for PvpRulesConfig::reveal_seconds; it is sent to everyone in the
// killer's area however far (NetZoneWide). Kills by monsters or the world reveal nothing. How faint it looks is up to
// the minimap.
//
// Assertions: `assert.kill_reveals <count>` (reveals this machine sees now) and `assert.kill_reveals_seen <count>`
// (different reveals this machine has seen since it started: a network script cannot time a 5 s mark on a loaded
// machine).
#pragma once

#include <expected>
#include <optional>
#include <set>
#include <string>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/combat.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_pvp_rules {

// Placeholder numbers and switches (insert before installing the module to change).
struct PvpRulesConfig {
    // How long the killer is revealed.
    float reveal_seconds = 5.0F;
    // The mark follows the killer (on) or stays where the killer stood at the kill (off).
    bool follow_killer = true;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
    [[nodiscard]] bool operator==(const PvpRulesConfig&) const = default;
};

// On a reveal mark, where the game is decided: whom it follows and the ticks it has left.
struct KillReveal {
    engine_api::Entity killer{};
    std::uint32_t ticks_left = 0;
};

// Whether a death reveals its killer: a player killed by another player (pure).
[[nodiscard]] bool reveals_killer(gameplay_api::CombatFaction victim,
                                  std::optional<gameplay_api::CombatFaction> killer);

// Numbers the reveal marks of this machine (a resource).
struct RevealCount {
    std::uint64_t count = 0;
};

// The names of every kill reveal this machine has had (a resource).
struct SeenKillReveals {  // NOLINT(bugprone-exception-escape): the implicit move of std::set may allocate
    std::set<std::string, std::less<>> names;
};

// Adds the PvP rules. Insert a PvpRulesConfig first to change the numbers (FatalError naming the field when invalid).
void install_pvp_rules(engine_api::App& app);

}  // namespace retreat::modules_pvp_rules
