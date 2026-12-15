// The text of a view tick in a command line a module issues (`melee.swing <yaw> <pitch> <view_tick>`): Rust's `{}` of
// an f64, the shortest text that reads back as the same value, never an exponent (MB4, added with the melee port; the
// f32 parts of a line use the engine's display_number).
#pragma once

#include <array>
#include <charconv>
#include <string>

namespace retreat::combat_kit {

[[nodiscard]] inline std::string view_tick_text(double view_tick) {
    std::array<char, 400> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), view_tick, std::chars_format::fixed);
    return {text.data(), result.ptr};
}

}  // namespace retreat::combat_kit
