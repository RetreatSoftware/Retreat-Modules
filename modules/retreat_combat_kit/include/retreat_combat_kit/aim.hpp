// Aiming (port of `aim.rs`; free aim, decided with the user): the camera looks over a shoulder and an attack leaves
// the body, so the body is aimed at what the center of the screen shows.
#pragma once

#include <optional>

#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::combat_kit {

// The view angles from `eye` towards `target`; empty when they are the same point.
[[nodiscard]] std::optional<gameplay_api::LookAngles> aim_angles(gameplay_api::Vec3 eye, gameplay_api::Vec3 target);

// The server tick others are drawn at, or 0 ("now") when this machine draws nobody from the server's past.
[[nodiscard]] double view_tick_for(engine_api::World& world, engine_api::Entity own);

// The angles from `from` (where the attack leaves the body) to what the center of the first camera (by name) shows
// within `range`; without a camera, the body's own view.
[[nodiscard]] std::optional<gameplay_api::LookAngles> aim_from_view(engine_api::World& world, engine_api::Entity own,
                                                                    gameplay_api::Vec3 from, float range,
                                                                    double view_tick);

}  // namespace retreat::combat_kit
