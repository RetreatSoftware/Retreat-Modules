// Which camera module drives a camera, and whose eyes it looks through (port of `camera_view.rs`). Render only: never
// replicated, set on each machine.
#pragma once

#include <string_view>

namespace retreat::gameplay_api {

// The module (its manifest id) that places this GameCamera after a follow command. Every camera module's follow
// command sets it, and each module places only the cameras whose driver is its own id, so following with another
// module takes the camera over without a stop command. `module` must point at a string literal.
struct CameraDriver {
    std::string_view module;
};

// On a player a camera of this machine looks through the eyes of (set and removed every frame by the camera module).
// Visual modules hide what would cover that view (the head, a helmet).
struct SeenFromEyes {};

}  // namespace retreat::gameplay_api
