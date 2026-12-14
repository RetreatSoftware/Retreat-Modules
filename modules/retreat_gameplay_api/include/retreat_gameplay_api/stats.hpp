// Character stats (port of `stats.rs`): strength, agility, intelligence and vitality. Players never assign points:
// every level adds fixed gains, a class adds its own per level, gear adds its stat affixes and abilities add buffs.
//
// The one rule is the pure derive_stats; its numbers (StatRules) belong to the module that computes stats
// (`progression`), which writes the result as CharacterStats on the body. Every other module reads only
// CharacterStats: health takes its maximum, vitals their pools, weapons and abilities their power. A body without it
// uses each module's own defaults.
//
// Gear stats: an affix whose id is a stat id (stat_id: `strength`, `agility`, `intelligence`, `vitality`) adds its
// value to that stat while the item is equipped (gear_stats). Other affixes are only text for now.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/grid_item.hpp"

namespace retreat::gameplay_api {

// One of the four stats.
enum class StatKind : std::uint8_t { Strength, Agility, Intelligence, Vitality };

inline constexpr std::array<StatKind, 4> all_stat_kinds = {StatKind::Strength, StatKind::Agility,
                                                           StatKind::Intelligence, StatKind::Vitality};

// The id used by affixes and data (`strength`).
[[nodiscard]] std::string_view stat_id(StatKind kind);
// Short name players read (`STR`).
[[nodiscard]] std::string_view stat_short(StatKind kind);
// The stat an affix id adds to, if it is one.
[[nodiscard]] std::optional<StatKind> stat_from_id(std::string_view id);

// The four numbers (may be negative while summing; derive_stats floors the total at 0). Sums saturate.
struct Stats {
    std::int32_t strength = 0;
    std::int32_t agility = 0;
    std::int32_t intelligence = 0;
    std::int32_t vitality = 0;

    constexpr Stats() = default;
    constexpr Stats(std::int32_t strength_value, std::int32_t agility_value, std::int32_t intelligence_value,
                    std::int32_t vitality_value)
        : strength(strength_value),
          agility(agility_value),
          intelligence(intelligence_value),
          vitality(vitality_value) {}

    [[nodiscard]] std::int32_t get(StatKind kind) const;
    void add(StatKind kind, std::int32_t amount);
    [[nodiscard]] Stats plus(Stats other) const;
    [[nodiscard]] Stats times(std::int32_t factor) const;
    // `STR 5  AGI 3  INT 2  VIT 4`.
    [[nodiscard]] std::string describe() const;

    static void net_fields(auto& self, auto&& field) {
        field("strength", self.strength);
        field("agility", self.agility);
        field("intelligence", self.intelligence);
        field("vitality", self.vitality);
    }
    [[nodiscard]] bool operator==(const Stats&) const = default;
};

// The stat affixes of `items` added up (pass the equipped items).
[[nodiscard]] Stats gear_stats(std::span<const GridItem> items);

// The numbers of derive_stats (held by the module that computes stats; the game's placeholders).
struct StatRules {
    // Stats at level 1, before class, gear and buffs.
    Stats base{};
    // Added for every level above 1, to every character.
    Stats per_level{};
    std::uint32_t base_health = 0;
    std::uint32_t health_per_vitality = 0;
    std::uint32_t base_stamina = 0;
    std::uint32_t stamina_per_agility = 0;
    std::uint32_t base_mana = 0;
    std::uint32_t mana_per_intelligence = 0;
    // Percent of damage added per point: melee by strength, bows by agility, spells and staffs by intelligence.
    std::uint32_t power_percent_per_point = 0;
    [[nodiscard]] bool operator==(const StatRules&) const = default;
};

// What a character's stats come to (on its body; shared, so other players see a level's worth).
struct CharacterStats {
    // The totals (none below 0).
    Stats stats{};
    std::uint32_t max_health = 0;
    std::uint32_t max_stamina = 0;
    std::uint32_t max_mana = 0;
    // Damage in percent of a weapon's or ability's own number (100: unchanged).
    std::uint32_t melee_power = 0;
    std::uint32_t ranged_power = 0;
    std::uint32_t spell_power = 0;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.character_stats"};
    static void net_fields(auto& self, auto&& field) {
        field("stats", self.stats);
        field("max_health", self.max_health);
        field("max_stamina", self.max_stamina);
        field("max_mana", self.max_mana);
        field("melee_power", self.melee_power);
        field("ranged_power", self.ranged_power);
        field("spell_power", self.spell_power);
    }
    [[nodiscard]] bool operator==(const CharacterStats&) const = default;
};

// The stats of a character of `level` (at least 1) whose class adds `class_per_level` for every level (none for the
// Adventurer phase), wearing `gear` (see gear_stats) and buffed by `buffs`.
[[nodiscard]] CharacterStats derive_stats(const StatRules& rules, std::uint32_t level, Stats class_per_level,
                                          Stats gear, Stats buffs);

// `damage` scaled by a power in percent (rounded down, at least 1 for any damage above 0).
[[nodiscard]] std::uint32_t scaled_damage(std::uint32_t damage, std::uint32_t power_percent);

// One temporary stat change (from an ability).
struct Buff {
    // The ability that gave it (one buff per ability: casting again renews it).
    std::string ability{};
    StatKind stat = StatKind::Strength;
    std::int32_t amount = 0;
    std::uint32_t ticks_left = 0;

    static void net_fields(auto& self, auto&& field) {
        field("ability", self.ability);
        field("stat", self.stat);
        field("amount", self.amount);
        field("ticks_left", self.ticks_left);
    }
    [[nodiscard]] bool operator==(const Buff&) const = default;
};

// The buffs on a character (on its body; shared). Written by `abilities`, read by whoever computes stats.
struct ActiveBuffs {
    std::vector<Buff> buffs{};

    // What the buffs add.
    [[nodiscard]] Stats stats() const;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.active_buffs"};
    static void net_fields(auto& self, auto&& field) {
        field("buffs", self.buffs);
    }
    [[nodiscard]] bool operator==(const ActiveBuffs&) const = default;
};

}  // namespace retreat::gameplay_api
