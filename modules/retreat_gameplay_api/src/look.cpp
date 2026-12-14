#include "retreat_gameplay_api/look.hpp"

#include "retreat_coresdk_math/trig.hpp"

namespace retreat::gameplay_api {

GroundAxes horizontal_axes(float yaw) {
    // Deterministic trig: the same bits on every platform, so predictions agree with the server.
    const auto turn = coresdk_math::sine_cosine(yaw);
    return GroundAxes{.forward = Vec3{-turn.sine_value, 0.0F, -turn.cosine_value},
                      .right = Vec3{turn.cosine_value, 0.0F, -turn.sine_value}};
}

Vec3 view_direction(LookAngles look) {
    const GroundAxes axes = horizontal_axes(look.yaw);
    const auto pitch = coresdk_math::sine_cosine(look.pitch);
    return (axes.forward * pitch.cosine_value) + (Vec3{0.0F, 1.0F, 0.0F} * pitch.sine_value);
}

}  // namespace retreat::gameplay_api
