// The match module's tuning numbers. A game changes them by inserting the resource before install_match.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>

#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_match {

struct MatchConfig {
    float length_seconds = 300.0F;
    // How long the result is shown before the next match starts.
    float result_seconds = 10.0F;
    std::int32_t points_per_kill = 1;
    // Added on a self-kill or a world death; normally negative.
    std::int32_t points_per_self_kill = -1;
    // Heard by everyone when a new match starts.
    std::optional<gameplay_api::SoundCue> start_sound{};
    // Heard by everyone when the match is over.
    std::optional<gameplay_api::SoundCue> end_sound{};

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, gameplay_api::GameplayError> validate() const;
};

}  // namespace retreat::modules_match
