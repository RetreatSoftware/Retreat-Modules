#include "retreat_gameplay_api/stats.hpp"

#include <algorithm>
#include <format>
#include <limits>

namespace retreat::gameplay_api {

namespace {

// Rust's i32 saturation.
std::int32_t saturate_i32(std::int64_t value) {
    return static_cast<std::int32_t>(std::clamp<std::int64_t>(value, std::numeric_limits<std::int32_t>::min(),
                                                              std::numeric_limits<std::int32_t>::max()));
}

}  // namespace

std::string_view stat_id(StatKind kind) {
    switch (kind) {
        case StatKind::Strength:
            return "strength";
        case StatKind::Agility:
            return "agility";
        case StatKind::Intelligence:
            return "intelligence";
        case StatKind::Vitality:
            break;
    }
    return "vitality";
}

std::string_view stat_short(StatKind kind) {
    switch (kind) {
        case StatKind::Strength:
            return "STR";
        case StatKind::Agility:
            return "AGI";
        case StatKind::Intelligence:
            return "INT";
        case StatKind::Vitality:
            break;
    }
    return "VIT";
}

std::optional<StatKind> stat_from_id(std::string_view id) {
    for (const StatKind kind : all_stat_kinds) {
        if (stat_id(kind) == id) {
            return kind;
        }
    }
    return std::nullopt;
}

std::int32_t Stats::get(StatKind kind) const {
    switch (kind) {
        case StatKind::Strength:
            return strength;
        case StatKind::Agility:
            return agility;
        case StatKind::Intelligence:
            return intelligence;
        case StatKind::Vitality:
            break;
    }
    return vitality;
}

void Stats::add(StatKind kind, std::int32_t amount) {
    const auto grow = [amount](std::int32_t& value) {
        value = saturate_i32(static_cast<std::int64_t>(value) + amount);
    };
    switch (kind) {
        case StatKind::Strength:
            grow(strength);
            return;
        case StatKind::Agility:
            grow(agility);
            return;
        case StatKind::Intelligence:
            grow(intelligence);
            return;
        case StatKind::Vitality:
            break;
    }
    grow(vitality);
}

Stats Stats::plus(Stats other) const {
    Stats total = *this;
    for (const StatKind kind : all_stat_kinds) {
        total.add(kind, other.get(kind));
    }
    return total;
}

Stats Stats::times(std::int32_t factor) const {
    const auto scaled = [factor](std::int32_t value) {
        return saturate_i32(static_cast<std::int64_t>(value) * factor);
    };
    return Stats{scaled(strength), scaled(agility), scaled(intelligence), scaled(vitality)};
}

std::string Stats::describe() const {
    std::string text;
    for (const StatKind kind : all_stat_kinds) {
        if (!text.empty()) {
            text += "  ";
        }
        text += std::format("{} {}", stat_short(kind), get(kind));
    }
    return text;
}

Stats gear_stats(std::span<const GridItem> items) {
    Stats total;
    for (const GridItem& item : items) {
        for (const auto& affix : item.affixes) {
            if (const std::optional<StatKind> kind = stat_from_id(affix.affix)) {
                total.add(*kind, affix.value);
            }
        }
    }
    return total;
}

CharacterStats derive_stats(const StatRules& rules, std::uint32_t level, Stats class_per_level, Stats gear,
                            Stats buffs) {
    const auto levels = static_cast<std::int32_t>(std::max(level, 1U));
    Stats total =
        rules.base.plus(rules.per_level.times(levels - 1)).plus(class_per_level.times(levels)).plus(gear).plus(buffs);
    total = Stats{std::max(total.strength, 0), std::max(total.agility, 0), std::max(total.intelligence, 0),
                  std::max(total.vitality, 0)};
    const auto points = [](std::int32_t value) { return static_cast<std::uint32_t>(std::max(value, 0)); };
    const auto power = [&rules, &points](std::int32_t value) {
        return 100U + points(value) * rules.power_percent_per_point;
    };
    return CharacterStats{
        .stats = total,
        .max_health = std::max(rules.base_health + points(total.vitality) * rules.health_per_vitality, 1U),
        .max_stamina = rules.base_stamina + points(total.agility) * rules.stamina_per_agility,
        .max_mana = rules.base_mana + points(total.intelligence) * rules.mana_per_intelligence,
        .melee_power = power(total.strength),
        .ranged_power = power(total.agility),
        .spell_power = power(total.intelligence)};
}

std::uint32_t scaled_damage(std::uint32_t damage, std::uint32_t power_percent) {
    if (damage == 0) {
        return 0;
    }
    const std::uint64_t scaled = static_cast<std::uint64_t>(damage) * power_percent / 100;
    return std::max(static_cast<std::uint32_t>(scaled), 1U);
}

Stats ActiveBuffs::stats() const {
    Stats total;
    for (const Buff& buff : buffs) {
        total.add(buff.stat, buff.amount);
    }
    return total;
}

}  // namespace retreat::gameplay_api
