// The module's game data: monster kinds and the placeholder numbers (port of `MonsterKind` and `MonstersConfig` of
// `lib.rs`). A game inserts a MonstersConfig (with kinds) before installing the module.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "retreat_gameplay_api/player.hpp"
#include "retreat_module_monsters/attacks.hpp"
#include "retreat_module_monsters/model.hpp"
#include "retreat_module_monsters/sounds_data.hpp"
#include "retreat_module_monsters/specials.hpp"

namespace retreat::modules_monsters {

// A kind of monster (game data; the testbed's are placeholders).
struct MonsterKind {
    // Stable id, one word (the map's spots name it).
    std::string id;
    std::string name;
    std::uint32_t health = 0;
    // Metres per second (chasing).
    float speed = 0.0F;
    // Metres per second walking home after a chase (empty: speed).
    std::optional<float> return_speed{};
    // It notices a player this near.
    float notice_radius = 0.0F;
    // It gives up a chase this far from home.
    float leash_radius = 0.0F;
    MonsterAttack attack{};
    // On first noticing a player (from Idle) it stands this long (its notice clip) before the chase; 0: at once.
    float notice_seconds = 0.0F;
    // After its death the body stays this long (its death clip plays), then goes; 0: at once.
    float death_seconds = 0.0F;
    float respawn_seconds = 0.0F;
    std::uint32_t xp = 0;
    // A table of the game's LootTables (empty: drops nothing).
    std::optional<std::string> loot_table{};
    std::uint32_t item_level = 0;
    // Color (sRGB) of a tinted model and scale of its model (1: the model's own size).
    Color3 color{};
    float scale = 1.0F;
    // Its body: capsule, hit shape and where its model stands (empty: the contract's CharacterSize). The one size
    // source of the kind.
    std::optional<gameplay_api::CharacterSize> size{};
    // Its own model (empty: MonstersConfig::model).
    std::optional<MonsterModel> model{};
    // A ranged kind's rules (empty: it closes in and swings).
    std::optional<MonsterRanged> ranged{};
    // A melee kind's committed strike on a spot (empty: the arc swing; never with ranged).
    std::optional<MonsterStrike> strike{};
    // A melee kind's committed sweep (empty: the arc swing; never with ranged, strike or area).
    std::optional<MonsterSweep> sweep{};
    // An area attack around it (empty: it swings, strikes or shoots; never with ranged or strike).
    std::optional<MonsterArea> area{};
    // Its specials besides the basic attack, in priority order.
    std::vector<MonsterSpecial> specials{};
    // Seconds after any special's last hit before another special may start.
    float special_gap_seconds = 0.0F;
    // A dungeon's boss: its death clears the dungeon (BossDefeated) and it does not come back until the dungeon is
    // reset.
    bool boss = false;
    // Fighting it plays the boss music (Fighting::boss_music): the boss and the mini-bosses.
    bool boss_music = false;
    // Its own sounds (default: silent).
    MonsterSounds sounds{};

    // Its body size (its own, or the players' `fallback`).
    [[nodiscard]] gameplay_api::CharacterSize body(const gameplay_api::CharacterSize& fallback) const {
        return size.value_or(fallback);
    }
    // Metres per second while walking home.
    [[nodiscard]] float speed_home() const {
        return return_speed.value_or(speed);
    }
    [[nodiscard]] bool operator==(const MonsterKind&) const = default;
};

// Monster data and placeholder numbers (insert before installing the module to change).
struct MonstersConfig {
    std::vector<MonsterKind> kinds{};
    // How long a drop lies on the ground.
    float drop_seconds = 120.0F;
    // How near a player must stand to open a drop.
    float drop_reach = 1.6F;
    // Side of a navigation cell.
    float nav_cell = 0.5F;
    std::optional<MonsterModel> model{};
    // How much stronger each tier above 1 makes a monster (its area's AreaRules::tier): health, damage and experience
    // are multiplied by this per tier above 1 (tier_strength). 1: every tier alike.
    float strength_per_tier = 1.0F;

    [[nodiscard]] const MonsterKind* kind(const std::string& id) const;
    // The model a kind is drawn with: its own, else the shared one (nullptr: a capsule).
    [[nodiscard]] const MonsterModel* model_of(const MonsterKind& kind_of) const;
    // Every problem of the data (empty when valid).
    [[nodiscard]] std::vector<std::string> problems() const;
    [[nodiscard]] bool operator==(const MonstersConfig&) const = default;
};

// How much stronger than tier 1 a monster in an area of `tier` is: `per_tier` to the power of the tiers above 1 (tier
// 0, the city, counts as 1).
[[nodiscard]] float tier_strength(float per_tier, std::uint32_t tier);

// `amount` made `strength` times stronger, rounded, at least 1 when `amount` was.
[[nodiscard]] std::uint32_t scaled(std::uint32_t amount, float strength);

}  // namespace retreat::modules_monsters
