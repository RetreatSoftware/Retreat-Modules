#include "retreat_module_third_person_camera/placement.hpp"

#include <array>
#include <cmath>
#include <format>
#include <utility>

#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_third_person_camera {
namespace {

using gameplay_api::Vec3;

[[nodiscard]] bool at_least_zero(float value) {
    return std::isfinite(value) && value >= 0.0F;
}

}  // namespace

std::expected<void, std::string> ShoulderConfig::validate() const {
    const std::array<std::pair<const char*, float>, 3> positive{
        {{"distance", distance}, {"wall_margin", wall_margin}, {"close_distance", close_distance}}};
    for (const auto& [field, value] : positive) {
        if (!(std::isfinite(value) && value > 0.0F)) {
            return std::unexpected(
                std::format("{} must be more than 0, got {}", field, engine_api::display_number(value)));
        }
    }
    if (!at_least_zero(pivot_height)) {
        return std::unexpected("pivot_height must be 0 or more");
    }
    if (!at_least_zero(shoulder_offset)) {
        return std::unexpected("shoulder_offset must be 0 or more");
    }
    const std::array<std::pair<const char*, float>, 2> close{{{"close_lift", close_lift}, {"close_tilt", close_tilt}}};
    for (const auto& [field, value] : close) {
        if (!at_least_zero(value)) {
            return std::unexpected(
                std::format("{} must be 0 or more, got {}", field, engine_api::display_number(value)));
        }
    }
    if (!(fov_degrees >= 1.0F && fov_degrees <= 179.0F)) {
        return std::unexpected("fov_degrees must be from 1 to 179");
    }
    return {};
}

ShoulderPoints shoulder_points(Vec3 feet, gameplay_api::LookAngles look, float side, const ShoulderConfig& config) {
    const Vec3 pivot = feet + Vec3{0.0F, config.pivot_height, 0.0F};
    const Vec3 right = gameplay_api::horizontal_axes(look.yaw).right;
    const Vec3 shoulder = pivot + (right * (config.shoulder_offset * side));
    return {.pivot = pivot,
            .shoulder = shoulder,
            .camera = shoulder - (gameplay_api::view_direction(look) * config.distance)};
}

float closeness(float behind, const ShoulderConfig& config) {
    return coresdk_math::clamp(1.0F - (behind / config.close_distance), 0.0F, 1.0F);
}

gameplay_api::LookAngles tilted(gameplay_api::LookAngles look, float closeness, const ShoulderConfig& config) {
    constexpr float steepest = -1.5F;
    return {.yaw = look.yaw, .pitch = coresdk_math::max_of(look.pitch - (config.close_tilt * closeness), steepest)};
}

}  // namespace retreat::modules_third_person_camera
