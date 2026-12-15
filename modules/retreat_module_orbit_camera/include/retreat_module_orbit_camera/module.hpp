// Orbit camera module: a GameCamera circles a point. `orbit.start <camera> <radius> <height>`, `orbit.stop`,
// `orbit.set_angle <degrees>`; the held actions `orbit_left` / `orbit_right` (arrow keys) turn it each fixed tick.
#pragma once

#include <optional>
#include <string>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"

namespace retreat::modules_orbit_camera {

// How fast a held orbit key turns the camera, per second of fixed time: exactly 90/64 degrees per tick at 64 Hz.
inline constexpr float orbit_degrees_per_second = 90.0F;

// What the module needs to place the camera each tick.
struct OrbitState {
    std::string camera{};         // the camera entity's name
    coresdk_math::Vec3 center{};  // the camera's target when `orbit.start` ran
    float radius = 0.0F;
    float height = 0.0F;
    float angle_degrees = 0.0F;  // 0 is on +z of the center, growing toward +x
};

// The running orbit, if any (a resource).
struct Orbit {
    std::optional<OrbitState> state{};
};

// Where the camera sits for `state`.
[[nodiscard]] coresdk_math::Vec3 orbit_position(const OrbitState& state);

void install_orbit_camera(engine_api::App& app);

}  // namespace retreat::modules_orbit_camera
