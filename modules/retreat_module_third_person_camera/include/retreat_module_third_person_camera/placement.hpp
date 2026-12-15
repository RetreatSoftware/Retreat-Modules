// The module's numbers and where the camera wants to be, without physics.
#pragma once

#include <expected>
#include <string>

#include "retreat_gameplay_api/look.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::modules_third_person_camera {

// Insert before install_third_person_camera to change them.
struct ShoulderConfig {
    // Height above the feet the view turns around.
    float pivot_height = 1.5F;
    // Distance behind the shoulder.
    float distance = 3.5F;
    // Sideways offset of the shoulder.
    float shoulder_offset = 0.6F;
    float fov_degrees = 70.0F;
    // How close the camera may get to geometry.
    float wall_margin = 0.2F;
    // A camera pushed closer than this behind the shoulder moves over the character and looks down, the more the
    // closer, so the character stays in the picture.
    float close_distance = 2.0F;
    // How far it rises when it is right behind the character, metres.
    float close_lift = 0.7F;
    // How far it then tilts down, radians.
    float close_tilt = 0.8F;

    // What is wrong, naming the field.
    [[nodiscard]] std::expected<void, std::string> validate() const;
};

// The three points of an over-the-shoulder view.
struct ShoulderPoints {
    // Inside the character's head: the cast starts here.
    gameplay_api::Vec3 pivot{};
    // Beside the head.
    gameplay_api::Vec3 shoulder{};
    // Behind the shoulder, when nothing is in the way.
    gameplay_api::Vec3 camera{};
};

// `side` is 1 for the right shoulder and -1 for the left.
[[nodiscard]] ShoulderPoints shoulder_points(gameplay_api::Vec3 feet, gameplay_api::LookAngles look, float side,
                                             const ShoulderConfig& config);

// 0 when the camera is at least close_distance behind the shoulder, 1 when it is right at it.
[[nodiscard]] float closeness(float behind, const ShoulderConfig& config);

// The view tilted down by what `closeness` asks, never past straight down.
[[nodiscard]] gameplay_api::LookAngles tilted(gameplay_api::LookAngles look, float closeness,
                                              const ShoulderConfig& config);

}  // namespace retreat::modules_third_person_camera
