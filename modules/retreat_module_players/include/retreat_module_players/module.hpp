// Players module: the server gives each joining client a box body `player_<id>` and takes it away when the client
// leaves. `player.move <x> <z>` (allowed for clients) nudges the sender's body; a client queues that line each tick
// while an arrow key is held. It uses only the engine's networking contract, never the transport.
#pragma once

#include <cstdint>
#include <string>
#include <utility>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"

namespace retreat::modules_players {

// Largest velocity change per axis one `player.move` may apply (units per second).
inline constexpr float max_move_per_command = 0.5F;
// Velocity change per axis queued each tick while a key is held. Measured in the `players` network scenario: 0.03125
// never overcomes friction, 0.25 made bodies fly off the sandbox ground. Keep it between 0.15 and 0.2.
inline constexpr float held_move_per_tick = 0.1875F;
// Height at which players appear.
inline constexpr float spawn_height = 0.6F;

// The entity name of client `id`'s player.
[[nodiscard]] std::string player_name(std::uint32_t client_id);
// Where client `id`'s player appears: a grid, so players do not start inside each other.
[[nodiscard]] coresdk_math::Vec3 spawn_position(std::uint32_t client_id);
// The movement `(x, z)` of one tick for the held keys; opposite keys cancel.
[[nodiscard]] std::pair<float, float> held_movement(bool left, bool right, bool forward, bool back);

void install_players(engine_api::App& app);

}  // namespace retreat::modules_players
