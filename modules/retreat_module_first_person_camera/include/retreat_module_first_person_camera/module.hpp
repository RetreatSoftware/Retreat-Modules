// First-person camera (port of `retreat_module_first_person_camera`): a GameCamera at a player's eyes, looking along
// the player's LookAngles. It only edits a GameCamera and marks the followed player with the contract's SeenFromEyes;
// no game state.
//
//  - `first_person.follow <camera> [player]`: without a player it follows this machine's player, as soon as there is
//    one. It makes this module the camera's CameraDriver, so a camera another camera module drove is taken over (and
//    `shoulder.follow` takes it back the same way). `first_person.stop <camera>` leaves the camera where it is.
//  - The eyes are CharacterSize::eye_height above the drawn feet (DrawnPose, every frame, Update), moved
//    FirstPersonConfig::forward ahead of the body's middle on the ground, so the view starts at the face, not inside
//    the skull. The body's capsule keeps the eyes off walls.
//  - The followed player has SeenFromEyes while a camera of this module drives through its eyes; `character_visuals`
//    then hides its head (and what is worn on it) on this machine only.
// Mouse look belongs to the module that turns the player.
#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "retreat_engine_api/app.hpp"
#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_first_person_camera {

// The manifest id, also this module's CameraDriver.
inline constexpr std::string_view module_id = "first_person_camera";

// Insert before install_first_person_camera to change the numbers.
struct FirstPersonConfig {
    // How far ahead of the body's middle the eyes are, on the ground, metres (the face's front: the view must not start
    // inside the head).
    float forward = 0.12F;
    float fov_degrees = 80.0F;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
};

// Where the eyes of a character with its feet at `feet` are.
[[nodiscard]] gameplay_api::Vec3 eye_position(gameplay_api::Vec3 feet, gameplay_api::LookAngles look, float eye_height,
                                              const FirstPersonConfig& config);

// Adds the camera.
void install_first_person_camera(engine_api::App& app);

}  // namespace retreat::modules_first_person_camera
