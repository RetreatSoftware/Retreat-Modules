// A kind's own sounds (game data; port of `MonsterSounds` and `MonsterSpecialSounds` of `lib.rs`; rules in sounds.hpp).
// The default is silent: a kind without sounds behaves as before.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_monsters {

using SoundCue = gameplay_api::SoundCue;

// The sounds of one special (all silent by default).
struct MonsterSpecialSounds {
    // The special's start (the mole digging in), from its first tick: heard far, it warns of a dangerous attack outside
    // the camera's view.
    std::optional<SoundCue> start{};
    // The special landing: the tick the server applies its (first) damage.
    std::optional<SoundCue> hit{};
    // A cue inside the special, cue_seconds after its start on this machine's clock.
    std::optional<SoundCue> cue{};
    float cue_seconds = 0.0F;

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner) const;
    [[nodiscard]] bool operator==(const MonsterSpecialSounds&) const = default;
};

struct MonsterSounds {
    // The attack's telegraph, from the wind-up's first tick (keep it within the wind-up).
    std::optional<SoundCue> bite_windup{};
    // The attack landing: the tick the server applies its damage (the end of the wind-up).
    std::optional<SoundCue> bite{};
    // A hit that took points without killing.
    std::optional<SoundCue> hurt{};
    // The alert cry: it was resting (or walking home) and now fights.
    std::optional<SoundCue> notice{};
    // Its own death cry, on top of the health module's death sound.
    std::optional<SoundCue> death{};
    // The sounds of each special, in the order of MonsterKind::specials (at most one entry per special).
    std::vector<MonsterSpecialSounds> specials{};
    // Idle chitters (one variant per chitter; empty: none), now and then while idle or walking home.
    std::vector<SoundCue> idle{};
    // Seconds between chitters on average (75% to 125%).
    float idle_every_seconds = 8.0F;
    // Metres within which a chitter is heard (above the engine's full-volume distance).
    float idle_reach = 15.0F;

    [[nodiscard]] std::vector<std::string> problems(const std::string& owner) const;
    [[nodiscard]] bool operator==(const MonsterSounds&) const = default;
};

}  // namespace retreat::modules_monsters
