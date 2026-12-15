// Fox walk module: `fox.set_speed <model> <speed>` writes the model's AnimationPlayback, picking and blending the
// Survey (idle), Walk and Run clips for that speed.
#pragma once

#include <vector>

#include "retreat_engine_api/animation_playback.hpp"
#include "retreat_engine_api/app.hpp"

namespace retreat::modules_fox_walk {

// Fastest speed the command accepts.
inline constexpr float max_speed = 10.0F;
// At or below this speed the model only plays the idle clip.
inline constexpr float idle_max_speed = 0.1F;
// Speeds at which the walk clip and the run clip have full weight.
inline constexpr float walk_speed = 1.0F;
inline constexpr float run_speed = 3.0F;

// The looping clips (never one with weight 0) for `speed`; their weights add up to 1.
[[nodiscard]] std::vector<engine_api::ClipPlayback> clips_for_speed(float speed);

void install_fox_walk(engine_api::App& app);

}  // namespace retreat::modules_fox_walk
