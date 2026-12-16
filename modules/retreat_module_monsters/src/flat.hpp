// Ground-plane vector helpers shared by the module's rules (the Rust `with_y(0.0)`, `xz().distance` and
// `try_normalize`).
#pragma once

#include <cmath>
#include <optional>

#include "retreat_coresdk_math/trig.hpp"
#include "retreat_coresdk_math/vec3.hpp"

namespace retreat::modules_monsters {

// Distance on the ground plane (heights ignored).
[[nodiscard]] inline float flat_distance(coresdk_math::Vec3 a, coresdk_math::Vec3 b) {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return std::sqrt((dx * dx) + (dz * dz));
}

// The unit vector of `value`, empty when it has no direction (zero, or not finite): Rust's `try_normalize`.
[[nodiscard]] inline std::optional<coresdk_math::Vec3> try_normalize(coresdk_math::Vec3 value) {
    const float length = std::sqrt(coresdk_math::dot(value, value));
    const float reciprocal = 1.0F / length;
    if (std::isfinite(reciprocal) && reciprocal > 0.0F) {
        return value * reciprocal;
    }
    return std::nullopt;
}

// `value` with its height set to 0.
[[nodiscard]] inline coresdk_math::Vec3 level(coresdk_math::Vec3 value) {
    return {value.x, 0.0F, value.z};
}

// The yaw that faces from `from` to `to` on the ground plane, empty when they are above each other.
[[nodiscard]] inline std::optional<float> yaw_towards(coresdk_math::Vec3 from, coresdk_math::Vec3 to) {
    const auto direction = try_normalize(level(to - from));
    if (!direction) {
        return std::nullopt;
    }
    return coresdk_math::arctangent2(-direction->x, -direction->z);
}

}  // namespace retreat::modules_monsters
