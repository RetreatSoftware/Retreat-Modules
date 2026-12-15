// The pure rules of saved characters (crawler plan, phase 1).
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/spawn.hpp"

namespace retreat::modules_player_spawn {

// This module's part of a character's records: `{feet: [x, y, z], yaw}`.
inline constexpr std::string_view place_record_part = "player_spawn";

// Where a character entering the world appears: its saved place when it is still a place of the map (finite, and inside
// an area when the map has areas), otherwise the spawn point of the home area (all spawn points for a map without
// areas) farthest from the others.
[[nodiscard]] std::optional<gameplay_api::SpawnPoint> entry_place(std::optional<gameplay_api::SpawnPoint> saved,
                                                                  const gameplay_api::MapAreas& areas,
                                                                  std::span<const gameplay_api::SpawnPoint> points,
                                                                  std::span<const gameplay_api::Vec3> occupied);

// The body name of a character's `entry`-th appearance: `character_<id>_<entry>`. A body that left keeps its name for
// the engine's rollback window, so a character that comes back at once gets a new name.
[[nodiscard]] std::string character_body_name(const gameplay_api::PlayingCharacter& character, std::uint64_t entry);

}  // namespace retreat::modules_player_spawn
