// The pure rules: which mood is playing, and how loud each loop is while it fades (port of mood.rs).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

#include "retreat_coresdk_math/vec3.hpp"

namespace retreat::modules_music {

// What the music is for. Ordered by urgency inside a dungeon: Dungeon < Combat < Boss.
enum class MusicMood : std::uint8_t {
    // This machine has no character yet (login and character screens).
    Menu,
    // In a safe area.
    Safe,
    // In a dangerous area with nothing fighting nearby.
    Dungeon,
    // A monster is fighting nearby.
    Combat,
    // A boss or mini-boss is fighting nearby.
    Boss
};

inline constexpr std::array<MusicMood, 5> all_moods = {MusicMood::Menu, MusicMood::Safe, MusicMood::Dungeon,
                                                       MusicMood::Combat, MusicMood::Boss};

// Its name in commands.
[[nodiscard]] std::string_view mood_word(MusicMood mood);

// What this machine's player is in the middle of, this tick.
struct Situation {
    enum class Kind : std::uint8_t { NoCharacter, SafeArea, Danger };
    Kind kind = Kind::NoCharacter;
    // Danger only: the most urgent fight nearby (true: a boss fight; nullopt: no fight).
    std::optional<bool> fight{};

    [[nodiscard]] static Situation no_character() {
        return {.kind = Kind::NoCharacter, .fight = std::nullopt};
    }
    [[nodiscard]] static Situation safe_area() {
        return {.kind = Kind::SafeArea, .fight = std::nullopt};
    }
    [[nodiscard]] static Situation danger(std::optional<bool> fight) {
        return {.kind = Kind::Danger, .fight = fight};
    }
    [[nodiscard]] bool operator==(const Situation&) const = default;
};

// The mood now and for how many ticks a more urgent one has been over.
struct MoodState {
    MusicMood mood = MusicMood::Menu;
    std::uint32_t calm_ticks = 0;
    [[nodiscard]] bool operator==(const MoodState&) const = default;
};

// The next tick's mood. A more urgent mood starts at once; a calmer one inside a dungeon only after `hold_ticks`
// without the urgent one, so a monster that drops its target for a moment does not restart the music. Leaving the
// dungeon changes it at once.
[[nodiscard]] MoodState next_mood(MoodState before, Situation situation, std::uint32_t hold_ticks);

// Whether a fight at `there` counts as near `here`: the distance, not its square, is compared (as the Rust build did;
// the two differ exactly at the boundary).
[[nodiscard]] bool within_radius(coresdk_math::Vec3 here, coresdk_math::Vec3 there, float radius);

// One tick of a fade: `level` (0 silent to 1 full) moves towards `target` by `step`.
[[nodiscard]] float fade_towards(float level, float target, float step);

}  // namespace retreat::modules_music
