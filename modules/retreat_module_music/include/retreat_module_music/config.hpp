// The game's loops and numbers (port of `MusicConfig`). Insert before installing the module.
#pragma once

#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"
#include "retreat_module_music/mood.hpp"

namespace retreat::modules_music {

struct MusicConfig {
    std::optional<gameplay_api::SoundCue> menu{};
    std::optional<gameplay_api::SoundCue> safe{};
    std::optional<gameplay_api::SoundCue> dungeon{};
    std::optional<gameplay_api::SoundCue> combat{};
    std::optional<gameplay_api::SoundCue> boss{};
    // Under the music in safe areas.
    std::optional<gameplay_api::SoundCue> safe_ambience{};
    // Under the music in dangerous areas (fights included).
    std::optional<gameplay_api::SoundCue> dungeon_ambience{};
    // A fighting monster this near (metres) is this player's fight.
    float combat_radius = 25.0F;
    // How long a fight's music outlives the fight.
    float hold_seconds = 5.0F;
    // How long a loop takes to fade fully in or out.
    float fade_seconds = 2.0F;

    // The music of `mood` (nullptr: none).
    [[nodiscard]] const gameplay_api::SoundCue* music(MusicMood mood) const;
    // The ambience of `mood` (nullptr: none).
    [[nodiscard]] const gameplay_api::SoundCue* ambience(MusicMood mood) const;
    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
    [[nodiscard]] bool operator==(const MusicConfig&) const = default;
};

}  // namespace retreat::modules_music
