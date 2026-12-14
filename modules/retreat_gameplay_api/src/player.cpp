#include "retreat_gameplay_api/player.hpp"

#include <cmath>
#include <format>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::gameplay_api {

std::expected<void, GameplayError> CharacterSize::validate() const {
    if (!(std::isfinite(radius) && radius > 0.0F)) {
        return std::unexpected(invalid_data("radius must be more than 0, got " + engine_api::display_number(radius)));
    }
    if (!(std::isfinite(height) && height >= 2.0F * radius)) {
        return std::unexpected(
            invalid_data("height must be at least twice the radius, got " + engine_api::display_number(height)));
    }
    if (!(eye_height >= 0.0F && eye_height <= height)) {
        return std::unexpected(invalid_data("eye_height must be within the character (0 to " +
                                            engine_api::display_number(height) + "), got " +
                                            engine_api::display_number(eye_height)));
    }
    return {};
}

std::string player_entity_name(PlayerId player) {
    return std::format("player_{}", player.value);
}

}  // namespace retreat::gameplay_api
