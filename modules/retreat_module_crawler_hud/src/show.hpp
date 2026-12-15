// The per-frame system and its render memory, shared by module.cpp and show.cpp.
#pragma once

#include <cstdint>

#include "retreat_engine_api/world.hpp"

namespace retreat::modules_crawler_hud {

// The last notice serial this machine saw and the seconds it has shown for (render state).
struct ChannelNoticeMemory {
    std::uint32_t serial = 0;
    float shown_seconds = 0.0F;
};

// Every frame: this machine's character's HUD (see module.hpp).
void show_hud(engine_api::World& world);

}  // namespace retreat::modules_crawler_hud
