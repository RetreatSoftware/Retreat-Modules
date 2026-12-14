// The sounds gameplay modules play (port of `sound.rs`). A module's config names its sounds (assets belong to the
// game); without one it is silent. These are the pure rules for turning a cue into the engine's one-shot SoundEvent.
#pragma once

#include <expected>
#include <optional>
#include <span>
#include <string>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// One sound of a game.
struct SoundCue {
    // A file in the game's assets (`sounds/shot.wav`).
    std::string path;
    // Linear volume, 0 to max_sound_volume.
    float volume = 1.0F;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, GameplayError> validate() const;
    // The event that plays this cue once under `id`, from `at` in the world (empty: heard the same everywhere).
    [[nodiscard]] engine_api::SoundEvent event(std::string id, std::optional<Vec3> at,
                                               engine_api::EffectTime time) const;
    [[nodiscard]] bool operator==(const SoundCue&) const = default;
};

// Checks every cue that is set.
[[nodiscard]] std::expected<void, GameplayError> validate_cues(std::span<const std::optional<SoundCue>* const> cues);

// When this machine shows or plays something `owner` did: at once, except that on a client another player is drawn in
// the server's past, and its sounds and effects wait for that view.
[[nodiscard]] engine_api::EffectTime event_time(const engine_api::NetLocalClient& client, PlayerId owner);

}  // namespace retreat::gameplay_api
