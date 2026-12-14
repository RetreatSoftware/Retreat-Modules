// Progression (port of `progression.rs`): experience, levels, classes and abilities as game data.
//
// An Adventurer phase (no class) before level 10; a class is chosen at 10 and gives its first ability; more abilities
// come at 15, 20 and 25; levels 30 and 60 exist as data but are off. Every refill of a dungeon chest and every monster
// kill gives experience.
//
//   XpAwarded (message, gameplay.rewards)        monsters, dungeon chests     progression (in gameplay.progress)
//   CharacterProgress (shared, on the body)      progression                  HUDs, abilities
//   KnownAbilities (shared)                      progression                  abilities
//   ClassCatalog, AbilityCatalog (resources)     the game (placeholder data)  progression, abilities
//
// Level and class survive death (they are saved by progression with the character).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retreat_engine_api/entity.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/stats.hpp"

namespace retreat::gameplay_api {

// Where experience came from.
enum class XpSource : std::uint8_t {
    Monster,
    Chest,
    Test  // a test button
};

// "Give `amount` experience to the character whose body is `body`" (message). Authoritative machine only.
struct XpAwarded {
    engine_api::Entity body{};
    std::uint32_t amount = 0;
    XpSource source = XpSource::Monster;
};

// A character's level, experience and class (on its body; shared).
struct CharacterProgress {
    std::uint32_t level = 0;
    // Experience gathered towards the next level.
    std::uint32_t xp = 0;
    // Experience the next level needs (0 at the highest level).
    std::uint32_t xp_to_next = 0;
    // ClassDef::id; empty in the Adventurer phase.
    std::optional<std::string> class_id{};

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.character_progress"};
    static void net_fields(auto& self, auto&& field) {
        field("level", self.level);
        field("xp", self.xp);
        field("xp_to_next", self.xp_to_next);
        field("class", self.class_id);
    }
    [[nodiscard]] bool operator==(const CharacterProgress&) const = default;
};

// The abilities a character can use now, in the order they were learned (on its body; shared).
struct KnownAbilities {
    std::vector<std::string> abilities{};

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.known_abilities"};
    static void net_fields(auto& self, auto&& field) {
        field("abilities", self.abilities);
    }
    [[nodiscard]] bool operator==(const KnownAbilities&) const = default;
};

// How many ability keys a character has (1 to this): the abilities module's keys and the HUD's ability bar read this
// one number.
inline constexpr std::size_t ability_key_count = 4;

// What a HUD writes before each ability: the key bound to its input action (`ability_<slot>`) as the player set it, or
// the slot number when no such action is registered (`actions` may be nullptr). One per slot.
[[nodiscard]] std::vector<std::string> ability_key_labels(const engine_api::InputActions* actions);

// The cooldowns running on a character (shared, on its body): (ability id, ticks left), sorted by id, and the casts so
// far. Kept by the `abilities` module.
struct AbilityCooldowns {
    std::vector<std::pair<std::string, std::uint32_t>> cooldowns{};
    std::uint32_t casts = 0;

    // Ticks until `ability` may be cast again (0: ready).
    [[nodiscard]] std::uint32_t cooldown(std::string_view ability) const;
    // Starts `ability`'s cooldown.
    void start(std::string_view ability, std::uint32_t ticks);
    // One tick of every cooldown; finished ones leave the list.
    void advance();

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.ability_cooldowns"};
    static void net_fields(auto& self, auto&& field) {
        field("cooldowns", self.cooldowns);
        field("casts", self.casts);
    }
    [[nodiscard]] bool operator==(const AbilityCooldowns&) const = default;
};

// An ability a class learns at a level.
struct ClassAbility {
    std::uint32_t level = 0;
    // AbilityDef::id.
    std::string ability{};
    // Off: listed as data but not learned yet (levels 30 and 60).
    bool enabled = false;
    [[nodiscard]] bool operator==(const ClassAbility&) const = default;
};

// A class (game data).
struct ClassDef {
    // Stable id, one word; saved with the character.
    std::string id{};
    std::string name{};
    // Stats the class adds for every level of the character.
    Stats per_level{};
    std::vector<ClassAbility> abilities{};
    [[nodiscard]] bool operator==(const ClassDef&) const = default;
};

struct AbilityCatalog;

// Every class of a game, and when a class is chosen (a resource).
struct ClassCatalog {
    // The level from which a character may (and is asked to) choose a class.
    std::uint32_t choose_at_level = 0;
    std::vector<ClassDef> classes{};

    // nullptr when there is no such class (Rust's `ClassCatalog::class`).
    [[nodiscard]] const ClassDef* class_of(std::string_view id) const;
    // Every problem of the data, checked against `abilities` (empty when it is valid).
    [[nodiscard]] std::vector<std::string> problems(const AbilityCatalog& abilities) const;
    [[nodiscard]] bool operator==(const ClassCatalog&) const = default;
};

// What an ability does (generic effects; the numbers are game data). Make one with the static functions, which leave
// the fields of the other kinds zero.
struct AbilityEffect {
    enum class Kind : std::uint8_t {
        Strike,  // a wide swing in front (melee power): arc_degrees, reach, damage
        Burst,   // hurts everything around the caster (spell power): radius, damage
        Bolt,    // a flying bolt where the caster aims (spell power): speed, range, radius, damage
        Heal,    // restores the caster's hit points (spell power): heal_amount
        Buff,    // raises a stat of the caster for a while: stat, amount, seconds
        Dash     // throws the caster forward where it looks: speed, seconds
    };

    Kind kind = Kind::Strike;
    float arc_degrees = 0.0F;
    float reach = 0.0F;
    float radius = 0.0F;
    float speed = 0.0F;
    float range = 0.0F;
    float seconds = 0.0F;
    std::uint32_t damage = 0;
    std::uint32_t heal_amount = 0;
    StatKind stat = StatKind::Strength;
    std::int32_t amount = 0;

    [[nodiscard]] static AbilityEffect strike(float arc_degrees, float reach, std::uint32_t damage);
    [[nodiscard]] static AbilityEffect burst(float radius, std::uint32_t damage);
    [[nodiscard]] static AbilityEffect bolt(float speed, float range, float radius, std::uint32_t damage);
    [[nodiscard]] static AbilityEffect heal(std::uint32_t hit_points);
    [[nodiscard]] static AbilityEffect buff(StatKind stat, std::int32_t amount, float seconds);
    [[nodiscard]] static AbilityEffect dash(float speed, float seconds);
    [[nodiscard]] bool operator==(const AbilityEffect&) const = default;
};

// An ability (game data).
struct AbilityDef {
    // Stable id, one word.
    std::string id{};
    std::string name{};
    std::uint32_t mana = 0;
    std::uint32_t stamina = 0;
    float cooldown_seconds = 0.0F;
    AbilityEffect effect{};
    [[nodiscard]] bool operator==(const AbilityDef&) const = default;
};

// Every ability of a game (a resource).
struct AbilityCatalog {
    std::vector<AbilityDef> abilities{};

    // nullptr when there is no such ability.
    [[nodiscard]] const AbilityDef* ability(std::string_view id) const;
    // Every problem of the data (empty when it is valid).
    [[nodiscard]] std::vector<std::string> problems() const;
    [[nodiscard]] bool operator==(const AbilityCatalog&) const = default;
};

// The abilities a character of `class_def` knows at `level`: the enabled ones of its level or below, in the order of
// their levels (then as listed).
[[nodiscard]] std::vector<std::string> unlocked_abilities(const ClassDef& class_def, std::uint32_t level);

}  // namespace retreat::gameplay_api
