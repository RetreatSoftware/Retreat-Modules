// Reading the frozen Rust values of `migration/reference/` in golden tests (CLAUDE.md "Rust golden coverage").
// Add the files a test reads with `retreat_golden_test` in its CMakeLists: web tests get them embedded.
#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <string>

namespace retreat::golden {

using Json = nlohmann::ordered_json;

// The reference file `name`; a test failure and a discarded value when it cannot be read.
inline Json load(const std::string& name) {
    std::ifstream stream(std::string(RETREAT_REFERENCE_DIR) + "/" + name, std::ios::binary);
    Json parsed = Json::parse(stream, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded()) << "cannot read migration/reference/" << name << " from " RETREAT_REFERENCE_DIR;
    return parsed;
}

// A float of a golden: `value`, `[value, "0xbits"]`, or a non-finite value written as a string.
inline float number(const Json& value) {
    if (value.is_array()) {
        return number(value[0]);
    }
    if (value.is_string()) {
        const auto text = value.get<std::string>();
        if (text == "NaN") {
            return std::numeric_limits<float>::quiet_NaN();
        }
        if (text != "inf" && text != "-inf") {
            ADD_FAILURE() << "not a golden float: " << text;
        }
        return text == "-inf" ? -std::numeric_limits<float>::infinity() : std::numeric_limits<float>::infinity();
    }
    return value.get<float>();
}

// The distance in representable floats between two numbers.
inline std::int64_t ulps_apart(float left, float right) {
    const auto key = [](float value) {
        const auto bits = static_cast<std::int32_t>(std::bit_cast<std::uint32_t>(value));
        return bits < 0 ? static_cast<std::int64_t>(INT32_MIN) - bits : static_cast<std::int64_t>(bits);
    };
    return std::abs(key(left) - key(right));
}

// Both zero up to the rounding noise of a trigonometric function (sin(pi) is not exactly 0), where counting units in
// the last place means nothing.
inline bool both_zero(float left, float right) {
    return std::abs(left) < 1e-6F && std::abs(right) < 1e-6F;
}

// A computed float: within 4 units in the last place (the C++ trigonometry is CoreSDK's, the Rust one was libm's), or
// within rounding noise of zero.
inline void expect_near(const Json& expected, float actual, const std::string& what) {
    const float want = number(expected);
    if (both_zero(want, actual)) {
        return;
    }
    EXPECT_LE(ulps_apart(want, actual), 4) << what << ": expected " << want << ", got " << actual;
}

// `[x, y, z]`, each a golden float.
template <class Vec>
Vec vec3(const Json& value) {
    return Vec{number(value[0]), number(value[1]), number(value[2])};
}

}  // namespace retreat::golden
