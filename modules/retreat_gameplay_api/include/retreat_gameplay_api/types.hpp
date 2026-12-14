// The math types of the contract, and the one error type of this library.
#pragma once

#include <cstdint>
#include <string>

#include "retreat_coresdk_math/vec2.hpp"
#include "retreat_coresdk_math/vec3.hpp"

namespace retreat::gameplay_api {

using Vec2 = coresdk_math::Vec2;
using Vec3 = coresdk_math::Vec3;

enum class GameplayErrorCode : std::uint8_t { InvalidData };

// What is wrong, naming the field or item, so a game developer can fix it from the message alone.
struct GameplayError {
    GameplayErrorCode code = GameplayErrorCode::InvalidData;
    std::string message;
};

[[nodiscard]] inline GameplayError invalid_data(std::string message) {
    return GameplayError{.code = GameplayErrorCode::InvalidData, .message = std::move(message)};
}

}  // namespace retreat::gameplay_api
