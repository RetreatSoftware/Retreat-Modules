// Sounds every weapon plays the same way (port of `sound.rs`).
#pragma once

#include <cstdint>

#include "retreat_engine_api/sound.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/sound.hpp"
#include "retreat_gameplay_api/weapon.hpp"

namespace retreat::weapon_kit {

// This machine's player hears its own weapon reload (`cue` nullptr: silent). Call it every tick: the id comes from the
// shots fired so far (a new reload needs a new shot), so each reload is heard once.
void play_reload(engine_api::SoundEvents& events, const gameplay_api::SoundCue* cue, gameplay_api::PlayerId player,
                 const gameplay_api::WeaponStatus& weapon, std::uint32_t shots);

}  // namespace retreat::weapon_kit
