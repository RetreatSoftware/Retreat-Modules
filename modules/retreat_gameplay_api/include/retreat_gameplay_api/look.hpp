// Where a player looks (port of `look.rs`).
#pragma once

#include "retreat_engine_api/net_state.hpp"
#include "retreat_gameplay_api/types.hpp"

namespace retreat::gameplay_api {

// A player's view angles in radians. Yaw turns about +Y (0 looks along -Z, positive turns left); pitch is positive
// upwards.
struct LookAngles {
    float yaw = 0.0F;
    float pitch = 0.0F;

    static constexpr engine_api::NetStateInfo net{.id = "gameplay.look"};
    static void net_fields(auto& self, auto&& field) {
        field("yaw", self.yaw);
        field("pitch", self.pitch);
    }
    [[nodiscard]] bool operator==(const LookAngles&) const = default;
};

// Unit directions on the ground for a yaw.
struct GroundAxes {
    Vec3 forward;
    Vec3 right;
};
[[nodiscard]] GroundAxes horizontal_axes(float yaw);

// The unit direction a player with these angles looks along.
[[nodiscard]] Vec3 view_direction(LookAngles look);

}  // namespace retreat::gameplay_api
