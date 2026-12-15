// Third-person camera (port of `retreat_module_third_person_camera`): looks over a player's shoulder along the player's
// LookAngles. It only edits a GameCamera; no game state.
//
//  - `shoulder.follow <camera> [player]`: without a player it follows this machine's player, as soon as there is one.
//    `shoulder.stop <camera>` leaves the camera where it is.
//  - The camera moves in front of anything between the head and its place (two ball casts: to the shoulder, then
//    back), so it never looks through a wall. Characters do not block it.
//  - Pushed closer than close_distance, it moves over the character and tilts down, so the character stays in the
//    picture; the crosshair then points lower than the player looks, and a weapon aims at what the center of the
//    screen shows.
//  - It follows where the engine draws the player (DrawnPose), every frame (Update).
//  - `shoulder.follow` makes it the camera's CameraDriver; a camera another camera module's follow command took over is
//    left alone.
// Mouse look itself belongs to the module that turns the player.
#pragma once

#include <string_view>

#include "retreat_engine_api/app.hpp"

namespace retreat::modules_third_person_camera {

// The manifest id, also this module's CameraDriver.
inline constexpr std::string_view module_id = "third_person_camera";

// Adds the camera. Insert a ShoulderConfig first to change the numbers.
void install_third_person_camera(engine_api::App& app);

}  // namespace retreat::modules_third_person_camera
