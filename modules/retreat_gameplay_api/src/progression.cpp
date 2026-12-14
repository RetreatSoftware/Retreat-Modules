#include "retreat_gameplay_api/progression.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <span>

namespace retreat::gameplay_api {

namespace {

// One word of lowercase letters, digits and `_`.
bool is_word_id(std::string_view id) {
    return !id.empty() &&
           std::ranges::all_of(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
}

}  // namespace

std::vector<std::string> ability_key_labels(const engine_api::InputActions* actions) {
    std::vector<std::string> labels;
    labels.reserve(ability_key_count);
    for (std::size_t slot = 1; slot <= ability_key_count; ++slot) {
        const std::string id = std::format("ability_{}", slot);
        if (actions != nullptr && actions->contains(id)) {
            labels.push_back(actions->key_label(id));
        } else {
            labels.push_back(std::format("{}", slot));
        }
    }
    return labels;
}

std::uint32_t AbilityCooldowns::cooldown(std::string_view ability) const {
    const auto found = std::ranges::find_if(cooldowns, [ability](const auto& entry) { return entry.first == ability; });
    return found == cooldowns.end() ? 0 : found->second;
}

void AbilityCooldowns::start(std::string_view ability, std::uint32_t ticks) {
    std::erase_if(cooldowns, [ability](const auto& entry) { return entry.first == ability; });
    if (ticks > 0) {
        cooldowns.emplace_back(std::string(ability), ticks);
        // A total order: ids are unique.
        std::ranges::sort(cooldowns);
    }
}

void AbilityCooldowns::advance() {
    for (auto& [id, ticks] : cooldowns) {
        if (ticks > 0) {
            --ticks;
        }
    }
    std::erase_if(cooldowns, [](const auto& entry) { return entry.second == 0; });
}

const ClassDef* ClassCatalog::class_of(std::string_view id) const {
    const auto found = std::ranges::find_if(classes, [id](const ClassDef& def) { return def.id == id; });
    return found == classes.end() ? nullptr : &*found;
}

std::vector<std::string> ClassCatalog::problems(const AbilityCatalog& abilities) const {
    std::vector<std::string> problems;
    for (std::size_t index = 0; index < classes.size(); ++index) {
        const ClassDef& def = classes[index];
        if (!is_word_id(def.id)) {
            problems.push_back(std::format("class id `{}` must be lowercase letters, digits and `_`", def.id));
        }
        const std::span<const ClassDef> earlier = std::span(classes).first(index);
        if (std::ranges::any_of(earlier, [&def](const ClassDef& other) { return other.id == def.id; })) {
            problems.push_back(std::format("class id `{}` is used twice", def.id));
        }
        for (const ClassAbility& learned : def.abilities) {
            if (abilities.ability(learned.ability) == nullptr) {
                problems.push_back(std::format("class `{}` learns unknown ability `{}`", def.id, learned.ability));
            }
            if (learned.level < choose_at_level) {
                problems.push_back(std::format("class `{}` learns `{}` at level {}, before a class is chosen ({})",
                                               def.id, learned.ability, learned.level, choose_at_level));
            }
        }
    }
    return problems;
}

AbilityEffect AbilityEffect::strike(float arc_degrees, float reach, std::uint32_t damage) {
    AbilityEffect effect;
    effect.kind = Kind::Strike;
    effect.arc_degrees = arc_degrees;
    effect.reach = reach;
    effect.damage = damage;
    return effect;
}

AbilityEffect AbilityEffect::burst(float radius, std::uint32_t damage) {
    AbilityEffect effect;
    effect.kind = Kind::Burst;
    effect.radius = radius;
    effect.damage = damage;
    return effect;
}

AbilityEffect AbilityEffect::bolt(float speed, float range, float radius, std::uint32_t damage) {
    AbilityEffect effect;
    effect.kind = Kind::Bolt;
    effect.speed = speed;
    effect.range = range;
    effect.radius = radius;
    effect.damage = damage;
    return effect;
}

AbilityEffect AbilityEffect::heal(std::uint32_t hit_points) {
    AbilityEffect effect;
    effect.kind = Kind::Heal;
    effect.heal_amount = hit_points;
    return effect;
}

AbilityEffect AbilityEffect::buff(StatKind stat, std::int32_t amount, float seconds) {
    AbilityEffect effect;
    effect.kind = Kind::Buff;
    effect.stat = stat;
    effect.amount = amount;
    effect.seconds = seconds;
    return effect;
}

AbilityEffect AbilityEffect::dash(float speed, float seconds) {
    AbilityEffect effect;
    effect.kind = Kind::Dash;
    effect.speed = speed;
    effect.seconds = seconds;
    return effect;
}

const AbilityDef* AbilityCatalog::ability(std::string_view id) const {
    const auto found = std::ranges::find_if(abilities, [id](const AbilityDef& def) { return def.id == id; });
    return found == abilities.end() ? nullptr : &*found;
}

std::vector<std::string> AbilityCatalog::problems() const {
    std::vector<std::string> problems;
    for (std::size_t index = 0; index < abilities.size(); ++index) {
        const AbilityDef& def = abilities[index];
        if (!is_word_id(def.id)) {
            problems.push_back(std::format("ability id `{}` must be lowercase letters, digits and `_`", def.id));
        }
        const std::span<const AbilityDef> earlier = std::span(abilities).first(index);
        if (std::ranges::any_of(earlier, [&def](const AbilityDef& other) { return other.id == def.id; })) {
            problems.push_back(std::format("ability id `{}` is used twice", def.id));
        }
        if (!(std::isfinite(def.cooldown_seconds) && def.cooldown_seconds >= 0.0F)) {
            problems.push_back(std::format("ability `{}` needs a cooldown of 0 seconds or more", def.id));
        }
    }
    return problems;
}

std::vector<std::string> unlocked_abilities(const ClassDef& class_def, std::uint32_t level) {
    std::vector<ClassAbility> learned;
    std::ranges::copy_if(class_def.abilities, std::back_inserter(learned),
                         [level](const ClassAbility& entry) { return entry.enabled && entry.level <= level; });
    std::ranges::stable_sort(learned, {}, &ClassAbility::level);
    std::vector<std::string> ids;
    ids.reserve(learned.size());
    for (const ClassAbility& entry : learned) {
        ids.push_back(entry.ability);
    }
    return ids;
}

}  // namespace retreat::gameplay_api
