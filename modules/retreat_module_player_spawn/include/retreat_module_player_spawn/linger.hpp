// The pure rules of the disconnect linger (crawler plan phase 4; the behaviour is in src/linger.cpp).
#pragma once

#include <cstdint>

#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::modules_player_spawn {

// Lingering bodies get player ids from here up: no client id reaches them.
inline constexpr std::uint32_t lingering_player_base = 0x8000'0000U;

// The player id a lingering body gets: one no client has.
[[nodiscard]] gameplay_api::PlayerId lingering_player_id(std::uint64_t entry);

// Whether a body in `area` (nullptr: none) must linger when its player stops playing: outside every safe area (a map
// without areas never lingers).
[[nodiscard]] bool lingers_in(const gameplay_api::MapAreas& areas, const gameplay_api::InArea* area);

}  // namespace retreat::modules_player_spawn
