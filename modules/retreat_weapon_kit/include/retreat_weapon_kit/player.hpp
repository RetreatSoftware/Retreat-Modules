// Who may shoot (port of `player.rs`).
#pragma once

#include <vector>

#include "retreat_engine_api/world.hpp"

namespace retreat::weapon_kit {

// Dead players are not there for a shot (the present decides, not the rewound past).
[[nodiscard]] std::vector<engine_api::Entity> dead_players(engine_api::World& world);

// Alive, and no finished match forbids fighting.
[[nodiscard]] bool may_fight(engine_api::World& world, engine_api::Entity character);

}  // namespace retreat::weapon_kit
