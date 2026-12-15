// What a character is doing, which way it faces and what it plays: pure rules.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/animation_playback.hpp"
#include "retreat_module_character_visuals/config.hpp"

namespace retreat::modules_character_visuals {

/// What a character is doing, as far as its looks go.
enum class Locomotion : std::uint8_t { Idle, Walk, Run, Air };

/// The word scripts use.
[[nodiscard]] std::string_view locomotion_name(Locomotion doing);

/// What this machine shows a player doing (a component). Not shared state: every machine derives its own.
struct VisualMotion {
    Locomotion doing = Locomotion::Idle;
    /// Yaw the character is drawn with.
    float facing = 0.0F;

    [[nodiscard]] bool operator==(const VisualMotion&) const = default;
};

/// `grounded` is the engine's readout, or empty for a character without one.
[[nodiscard]] Locomotion locomotion_of(coresdk_math::Vec3 velocity, std::optional<bool> grounded,
                                       const CharacterVisualsConfig& config);

/// The yaw (0 looks along -Z) of the movement, or `previous` for a character that barely moves along the ground.
[[nodiscard]] float facing_of(coresdk_math::Vec3 velocity, float previous, const CharacterVisualsConfig& config);

/// The facing of a character drawn at `from` and, `seconds` later, at `to`. A longer way than
/// `config.smoothing.snap_distance` is a teleport and keeps `previous`, like a character that barely moves.
/// ANOTHER player is drawn from the server's past, so its facing comes from how that picture moves, not from the
/// predicted present velocity: with two time bases the character turned away from its path at the end of a turn.
[[nodiscard]] float facing_of_drawn_movement(coresdk_math::Vec3 from, coresdk_math::Vec3 to, float seconds,
                                             float previous, const CharacterVisualsConfig& config);

/// The model's animation for what the character does at `velocity`.
[[nodiscard]] std::vector<engine_api::ClipPlayback> clips_for(const CharacterModel& model, Locomotion doing,
                                                              coresdk_math::Vec3 velocity);

}  // namespace retreat::modules_character_visuals
