// What a monster is doing (port of `Mode` in `brain.rs`).
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace retreat::modules_monsters {

enum class Mode : std::uint8_t {
    Idle,
    // It just noticed a player (from Idle): it stands facing it for its kind's notice_seconds, then chases.
    Notice,
    Chase,
    // A ranged kind only: a player came nearer than its keep_distance, so it backs away without turning.
    Back,
    Windup,
    Recover,
    Return,
    // Its special, from the start to the hit: the target's spot is marked and it does not turn.
    Special,
    // Standing after its special's hit.
    SpecialRecover,
};

// The script word of a mode (`assert.monster_mode`).
[[nodiscard]] std::string_view mode_word(Mode mode);
// The mode a script word names, if any.
[[nodiscard]] std::optional<Mode> mode_from_word(std::string_view word);

}  // namespace retreat::modules_monsters
