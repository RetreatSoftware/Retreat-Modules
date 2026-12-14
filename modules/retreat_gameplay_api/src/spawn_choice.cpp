#include "retreat_gameplay_api/spawn_choice.hpp"

#include <limits>

namespace retreat::gameplay_api {

std::optional<std::size_t> choose_spawn_point(std::span<const SpawnPoint> points, std::span<const Vec3> occupied) {
    std::optional<std::size_t> best;
    float farthest = 0.0F;
    for (std::size_t index = 0; index < points.size(); ++index) {
        float clearance = std::numeric_limits<float>::infinity();
        for (const Vec3& position : occupied) {
            const float distance = coresdk_math::length_squared(position - points[index].feet);
            // Rust's f32::min keeps the other value when one is NaN.
            if (distance < clearance) {
                clearance = distance;
            }
        }
        if (!best.has_value() || clearance > farthest) {
            best = index;
            farthest = clearance;
        }
    }
    return best;
}

}  // namespace retreat::gameplay_api
