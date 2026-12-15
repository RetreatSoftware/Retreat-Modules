// Sound effects module: decides which sound plays when; the engine plays it.
//
// - `sfx.play <path>`: a one-shot effect named `sfx_<n>`.
// - `sfx.music <path>|off`: starts the looping music `sfx_music` (replacing the old one), or stops it.
// - Action `sfx_beep` (key P): `sfx.play sounds/beep.wav`, the sandbox's test sound.
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_sfx {

// Name of the music entity.
inline constexpr std::string_view music_entity_name = "sfx_music";

void install_sfx(engine_api::App& app);

}  // namespace retreat::modules_sfx
