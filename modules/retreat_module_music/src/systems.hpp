#pragma once

#include "retreat_engine_api/world.hpp"

namespace retreat::modules_music {

// Each tick: this machine's mood and its loops (loops.cpp).
void play_music(engine_api::World& world);

}  // namespace retreat::modules_music
