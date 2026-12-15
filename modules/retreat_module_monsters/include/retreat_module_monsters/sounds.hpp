// A monster kind's own sounds (Rust `sounds.rs`): the bite's telegraph and snap, a hurt cry, idle chitters, the alert
// and death cries and a special's cues, each opt-in on MonsterSounds (silent by default).
//
// Every machine hears them from shared state only (CLAUDE.md "Sounds"): the Monster it receives, once per id, ids from
// synced counters, so a replay or a correction never repeats one. The first sight of a monster is silent (its counts
// may be old). Ids: `monster_<what>/<entity name>/<count>`.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_module_monsters/mode.hpp"
#include "retreat_module_monsters/monster.hpp"

namespace retreat::modules_monsters {

// What this machine last heard of one monster.
struct MonsterSoundMemory {
    std::uint32_t swings = 0;
    std::uint32_t hurts = 0;
    std::uint32_t chitters = 0;
    // The swing number whose wind-up telegraph was heard (or would have been: the first sight).
    std::uint32_t windup_of = 0;
    std::uint32_t specials = 0;
    // The special number whose start was heard (or would have been: the first sight).
    std::uint32_t special_of = 0;
    // Ticks this machine has seen the special `special_of` running (0 on its first tick seen).
    std::uint32_t special_ticks = 0;
    // The special number whose inner cue was heard (or would have been: the first sight).
    std::uint32_t special_cue_of = 0;
    bool alive = false;
    bool fighting = false;
    // Alert cries heard from this monster (their ids).
    std::uint32_t notices = 0;

    [[nodiscard]] bool operator==(const MonsterSoundMemory&) const = default;
};

// One sound of a monster, with the count its id carries.
struct MonsterSound {
    enum class Kind : std::uint8_t {
        BiteWindup,
        Bite,
        Hurt,
        Chitter,
        // A special's start, under the number of the special it leads to.
        SpecialStart,
        // A special landing.
        SpecialHit,
        // The cue inside a special (MonsterSounds::special_cue), under the special's number.
        SpecialCue,
        // The alert cry, under this machine's count of them.
        Notice,
        Death
    };
    Kind kind = Kind::Death;
    std::uint32_t number = 0;

    // The id's first part (`monster_<what>`).
    [[nodiscard]] const char* what() const;
    // The count in the id (a death is always 1).
    [[nodiscard]] std::uint32_t count() const;
    [[nodiscard]] bool operator==(const MonsterSound&) const = default;
};

struct MonsterSoundsDue {
    std::vector<MonsterSound> sounds;
    MonsterSoundMemory memory;
};

// The sounds due for `monster` given what was heard before (empty: the first sight, silent), and the new memory. A dead
// monster's telegraph is not heard. `special_cue_ticks`: the kind's cue inside its special, that many ticks after the
// special's first tick seen here (empty: no cue). Pure; called once per tick.
[[nodiscard]] MonsterSoundsDue monster_sounds(const std::optional<MonsterSoundMemory>& heard, const Monster& monster,
                                              bool alive, std::optional<std::uint32_t> special_cue_ticks);

// Whether a monster in `mode` counts towards its next idle chitter (idle at home or walking home). Pure.
[[nodiscard]] constexpr bool chitters_while(Mode mode) {
    return mode == Mode::Idle || mode == Mode::Return;
}

// Ticks between the `chitters`-th chitter of the monster `name` and the next: 75% to 125% of `every_ticks` (at least
// 1).
[[nodiscard]] std::uint32_t chitter_gap_ticks(std::uint32_t every_ticks, const std::string& name,
                                              std::uint32_t chitters);

// Which of `variants` idle cues the `chitters`-th chitter of `name` plays.
[[nodiscard]] std::size_t chitter_variant(std::size_t variants, const std::string& name, std::uint32_t chitters);

// On a monster whose kind chitters (authoritative machine only): ticks idle since its last chitter.
struct ChitterClock {
    std::uint32_t ticks = 0;
};

// What each monster this machine has was last heard doing, by entity name. A resource (local to this machine, never
// part of the simulation).
struct HeardMonsters {  // NOLINT(bugprone-exception-escape): the implicit destructor of a std::map member cannot throw
                        // in practice.
    std::map<std::string, MonsterSoundMemory> memory{};
};

}  // namespace retreat::modules_monsters
