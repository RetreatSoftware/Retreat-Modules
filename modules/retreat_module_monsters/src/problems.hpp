// Small helpers for the data checks (`problems`) of the module's config types.
#pragma once

#include <cmath>
#include <string>
#include <string_view>

#include "retreat_engine_api/number_text.hpp"

namespace retreat::modules_monsters {

// A finite number above 0.
[[nodiscard]] inline bool is_positive(float value) {
    return std::isfinite(value) && value > 0.0F;
}

// A finite number of 0 or more.
[[nodiscard]] inline bool is_unsigned(float value) {
    return std::isfinite(value) && value >= 0.0F;
}

// "<owner>: <prefix>.<field> must be more than 0, got <value>".
[[nodiscard]] inline std::string more_than_zero(std::string_view owner, std::string_view prefix, std::string_view field,
                                                float value) {
    return std::string(owner) + ": " + std::string(prefix) + "." + std::string(field) + " must be more than 0, got " +
           engine_api::display_number(value);
}

// "<owner>: <prefix>.<field> must be 0 or more, got <value>".
[[nodiscard]] inline std::string zero_or_more(std::string_view owner, std::string_view prefix, std::string_view field,
                                              float value) {
    return std::string(owner) + ": " + std::string(prefix) + "." + std::string(field) + " must be 0 or more, got " +
           engine_api::display_number(value);
}

[[nodiscard]] inline std::string number_text(float value) {
    return engine_api::display_number(value);
}

}  // namespace retreat::modules_monsters
