// The data checks of the module's config (port of `MonstersConfig::problems`, `MonsterSounds::problems`,
// `tier_strength` and `scaled` in `lib.rs`).
#include "retreat_module_monsters/config.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "problems.hpp"
#include "retreat_engine_api/sound.hpp"

namespace retreat::modules_monsters {

namespace {

// What is wrong with `cue`, if it is set and invalid.
std::optional<std::string> cue_problem(const std::optional<SoundCue>& cue) {
    if (!cue) {
        return std::nullopt;
    }
    const auto valid = cue->validate();
    if (valid) {
        return std::nullopt;
    }
    return valid.error().message;
}

// `base` to a whole power, rounded to float once, at the end. This reproduces Rust's `f32::powi` as the recorded native
// build computed it (there LLVM turns it into `powf`; migration/reference/progression.json): squaring in float instead
// is one unit in the last place off from the fourth tier on. Double arithmetic is the same bits native and in wasm.
float float_power(float base, std::uint32_t exponent) {
    double result = 1.0;
    auto square = static_cast<double>(base);
    while (exponent != 0) {
        if ((exponent & 1U) != 0U) {
            result *= square;
        }
        square *= square;
        exponent /= 2;
    }
    return static_cast<float>(result);
}

void append(std::vector<std::string>& into, const std::vector<std::string>& more) {
    into.insert(into.end(), more.begin(), more.end());
}

// The problems of one kind, naming it.
std::vector<std::string> kind_problems(const MonsterKind& kind) {
    std::vector<std::string> found;
    const std::string owner = "monster kind `" + kind.id + "`";
    const auto positive = std::to_array<std::pair<const char*, float>>({{"speed", kind.speed},
                                                                        {"notice_radius", kind.notice_radius},
                                                                        {"leash_radius", kind.leash_radius},
                                                                        {"respawn_seconds", kind.respawn_seconds},
                                                                        {"attack.reach", kind.attack.reach},
                                                                        {"scale", kind.scale},
                                                                        {"return_speed", kind.speed_home()}});
    for (const auto& [field, value] : positive) {
        if (!is_positive(value)) {
            found.push_back(owner + ": " + field + " must be more than 0, got " + number_text(value));
        }
    }
    if (kind.health == 0) {
        found.push_back(owner + " has no health");
    }
    const auto unsigned_fields =
        std::to_array<std::pair<const char*, float>>({{"notice_seconds", kind.notice_seconds},
                                                      {"death_seconds", kind.death_seconds},
                                                      {"attack.windup_seconds", kind.attack.windup_seconds},
                                                      {"attack.recover_seconds", kind.attack.recover_seconds}});
    for (const auto& [field, value] : unsigned_fields) {
        if (!is_unsigned(value)) {
            found.push_back(owner + ": " + field + " must be 0 or more, got " + number_text(value));
        }
    }
    if (kind.size) {
        const auto valid = kind.size->validate();
        if (!valid) {
            found.push_back(owner + ": size: " + valid.error().message);
        }
    }
    if (kind.model) {
        append(found, kind.model->problems(owner));
    }
    if (kind.ranged) {
        append(found, kind.ranged->problems(owner, kind.attack.reach));
    }
    if (kind.strike) {
        append(found, kind.strike->problems(owner));
        if (kind.ranged) {
            found.push_back(owner + " has both `ranged` and `strike`: a kind attacks one way");
        }
    }
    if (kind.sweep) {
        append(found, kind.sweep->problems(owner));
        if (kind.ranged || kind.strike || kind.area) {
            found.push_back(owner + " has `sweep` with `ranged`, `strike` or `area`: a kind attacks one way");
        }
        if (kind.attack.reach > kind.sweep->reach) {
            found.push_back(owner + ": attack.reach " + number_text(kind.attack.reach) + " is beyond sweep.reach " +
                            number_text(kind.sweep->reach) + ": it would wind up at a player its sweep cannot reach");
        }
    }
    if (kind.area) {
        append(found, kind.area->problems(owner, kind.attack.reach));
        if (kind.ranged || kind.strike) {
            found.push_back(owner + " has `area` with `ranged` or `strike`: a kind attacks one way");
        }
    }
    for (std::size_t index = 0; index < kind.specials.size(); ++index) {
        const MonsterSpecial& special = kind.specials[index];
        const std::string special_owner = owner + " special " + std::to_string(index);
        append(found, special.problems(special_owner, kind.attack.reach));
        if (kind.model && index < kind.model->clips.specials.size()) {
            const MonsterSpecialClips& clips = kind.model->clips.specials[index];
            if (std::fabs(clips.hit_seconds - special.hit_seconds) > 1e-4F) {
                found.push_back(special_owner + ": special.hit_seconds " + number_text(special.hit_seconds) +
                                " differs from its clips' hit time " + number_text(clips.hit_seconds) +
                                ": the hit must land at the clips' hit time");
            }
        }
    }
    if (kind.model && !kind.model->clips.specials.empty() &&
        kind.model->clips.specials.size() != kind.specials.size()) {
        found.push_back(owner + ": its model has clips for " + std::to_string(kind.model->clips.specials.size()) +
                        " specials but it has " + std::to_string(kind.specials.size()) +
                        ": give each special its clips, in the same order");
    }
    if (kind.sounds.specials.size() > kind.specials.size()) {
        found.push_back(owner + ": sounds.specials lists " + std::to_string(kind.sounds.specials.size()) +
                        " specials but it has " + std::to_string(kind.specials.size()));
    }
    if (!is_unsigned(kind.special_gap_seconds)) {
        found.push_back(owner + ": special_gap_seconds must be 0 or more, got " +
                        number_text(kind.special_gap_seconds));
    }
    append(found, kind.sounds.problems(owner));
    return found;
}

}  // namespace

std::vector<std::string> MonsterSpecialSounds::problems(const std::string& owner) const {
    std::vector<std::string> found;
    const auto cues = std::to_array<std::pair<const char*, const std::optional<SoundCue>*>>(
        {{"start", &start}, {"hit", &hit}, {"cue", &cue}});
    for (const auto& [field, one] : cues) {
        if (const auto problem = cue_problem(*one)) {
            found.push_back(owner + "." + field + ": " + *problem);
        }
    }
    if (cue && !(is_positive(cue_seconds))) {
        found.push_back(owner + ".cue_seconds must be more than 0 with a cue, got " + number_text(cue_seconds));
    }
    return found;
}

std::vector<std::string> MonsterSounds::problems(const std::string& owner) const {
    std::vector<std::string> found;
    const auto cues = std::to_array<std::pair<const char*, const std::optional<SoundCue>*>>(
        {{"bite_windup", &bite_windup}, {"bite", &bite}, {"hurt", &hurt}, {"notice", &notice}, {"death", &death}});
    for (const auto& [field, one] : cues) {
        if (const auto problem = cue_problem(*one)) {
            found.push_back(owner + ": sounds." + field + ": " + *problem);
        }
    }
    for (std::size_t index = 0; index < specials.size(); ++index) {
        append(found, specials[index].problems(owner + ": sounds.specials[" + std::to_string(index) + "]"));
    }
    for (std::size_t index = 0; index < idle.size(); ++index) {
        if (const auto valid = idle[index].validate(); !valid) {
            found.push_back(owner + ": sounds.idle[" + std::to_string(index) + "]: " + valid.error().message);
        }
    }
    if (!idle.empty()) {
        if (!is_positive(idle_every_seconds)) {
            found.push_back(owner + ": sounds.idle_every_seconds must be more than 0, got " +
                            number_text(idle_every_seconds));
        }
        if (!(std::isfinite(idle_reach) && idle_reach > engine_api::sound_full_volume_distance)) {
            found.push_back(owner + ": sounds.idle_reach must be more than " +
                            number_text(engine_api::sound_full_volume_distance) + " m, got " + number_text(idle_reach));
        }
    }
    return found;
}

const MonsterKind* MonstersConfig::kind(const std::string& id) const {
    const auto found = std::ranges::find_if(kinds, [&](const MonsterKind& item) { return item.id == id; });
    return found == kinds.end() ? nullptr : &*found;
}

const MonsterModel* MonstersConfig::model_of(const MonsterKind& kind_of) const {
    if (kind_of.model) {
        return &*kind_of.model;
    }
    return model ? &*model : nullptr;
}

std::vector<std::string> MonstersConfig::problems() const {
    std::vector<std::string> found;
    for (std::size_t index = 0; index < kinds.size(); ++index) {
        const MonsterKind& item = kinds[index];
        const bool twice = std::any_of(kinds.begin(), kinds.begin() + static_cast<std::ptrdiff_t>(index),
                                       [&](const MonsterKind& other) { return other.id == item.id; });
        if (twice) {
            found.push_back("monster kind `" + item.id + "` is listed twice");
        }
        append(found, kind_problems(item));
    }
    if (model) {
        append(found, model->problems("the shared monster model"));
    }
    if (!is_positive(strength_per_tier)) {
        found.push_back("strength_per_tier must be more than 0, got " + number_text(strength_per_tier));
    }
    if (!is_positive(nav_cell)) {
        found.push_back("nav_cell must be more than 0, got " + number_text(nav_cell));
    }
    return found;
}

float tier_strength(float per_tier, std::uint32_t tier) {
    return float_power(per_tier, tier > 0 ? tier - 1 : 0);
}

std::uint32_t scaled(std::uint32_t amount, float strength) {
    if (amount == 0) {
        return 0;
    }
    const float rounded = std::round(static_cast<float>(amount) * strength);
    // Saturates as Rust's `as u32` does (4294967296 is the first float above the range).
    std::uint32_t value = 0;
    if (rounded >= 4294967296.0F) {
        value = std::numeric_limits<std::uint32_t>::max();
    } else if (rounded > 0.0F) {
        value = static_cast<std::uint32_t>(rounded);
    }
    return std::max<std::uint32_t>(value, 1);
}

}  // namespace retreat::modules_monsters
