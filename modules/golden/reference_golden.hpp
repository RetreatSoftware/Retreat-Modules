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
#include <initializer_list>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

namespace retreat::golden {

using Json = nlohmann::ordered_json;

// The reference file `name`; a test failure and a discarded value when it cannot be read.
inline Json load(const std::string& name) {
    std::ifstream stream(std::string(RETREAT_REFERENCE_DIR) + "/" + name, std::ios::binary);
    Json parsed = Json::parse(stream, nullptr, false);
    EXPECT_FALSE(parsed.is_discarded()) << "cannot read migration/reference/" << name << " from " RETREAT_REFERENCE_DIR;
    return parsed;
}

// The byte ranges of the direct children of the object or array that opens at `text[open]`, and for an object their
// keys. A plain scan (strings and escapes are skipped), far cheaper than building the values: a golden test of a big
// file builds only the part it needs, because parsing a megabyte in a debug build alone costs the test's 0.1 s.
struct Children {
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    std::vector<std::string> keys;
};

// The end (one past) of the string that opens at `text[at]`.
inline std::size_t string_end(const std::string& text, std::size_t at) {
    for (++at; at < text.size(); ++at) {
        if (text[at] == '\\') {
            ++at;
        } else if (text[at] == '"') {
            return at + 1;
        }
    }
    return text.size();
}

// The end (one past) of the value that starts at `text[at]`: a string, an object or array (nested ones included), or
// a number, boolean or null.
inline std::size_t value_end(const std::string& text, std::size_t at) {
    if (text[at] == '"') {
        return string_end(text, at);
    }
    if (text[at] != '{' && text[at] != '[') {
        while (at < text.size() && text[at] != ',' && text[at] != '}' && text[at] != ']' && text[at] != ' ' &&
               text[at] != '\n' && text[at] != '\r' && text[at] != '\t') {
            ++at;
        }
        return at;
    }
    int depth = 0;
    while (at < text.size()) {
        const char c = text[at];
        if (c == '"') {
            at = string_end(text, at);
            continue;
        }
        depth += (c == '{' || c == '[') ? 1 : 0;
        depth -= (c == '}' || c == ']') ? 1 : 0;
        ++at;
        if (depth == 0) {
            break;
        }
    }
    return at;
}

inline std::size_t skip_spaces(const std::string& text, std::size_t at) {
    while (at < text.size() &&
           (text[at] == ' ' || text[at] == '\n' || text[at] == '\r' || text[at] == '\t' || text[at] == ',')) {
        ++at;
    }
    return at;
}

inline Children children_of(const std::string& text, std::size_t open) {
    Children found;
    const bool is_object = text[open] == '{';
    std::size_t at = skip_spaces(text, open + 1);
    while (at < text.size() && text[at] != '}' && text[at] != ']') {
        std::string key;
        if (is_object) {
            const std::size_t key_end = string_end(text, at);
            key = text.substr(at + 1, key_end - at - 2);
            at = skip_spaces(text, key_end);
            ++at;  // the colon
            at = skip_spaces(text, at);
        }
        const std::size_t end = value_end(text, at);
        found.spans.emplace_back(at, end);
        found.keys.push_back(std::move(key));
        at = skip_spaces(text, end);
    }
    return found;
}

inline std::string read_text(const std::string& name) {
    std::ifstream stream(std::string(RETREAT_REFERENCE_DIR) + "/" + name, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// Only the top-level entries `keys` of the reference file `name`: the same values `load` gives for them.
inline Json load_keys(const std::string& name, std::initializer_list<const char*> keys) {
    const std::string text = read_text(name);
    const std::size_t open = text.find('{');
    EXPECT_NE(open, std::string::npos) << "cannot read migration/reference/" << name << " from " RETREAT_REFERENCE_DIR;
    Json result = Json::object();
    if (open == std::string::npos) {
        return result;
    }
    const Children top = children_of(text, open);
    for (const char* key : keys) {
        const auto found = std::ranges::find(top.keys, std::string(key));
        EXPECT_NE(found, top.keys.end()) << name << " has no entry " << key;
        if (found != top.keys.end()) {
            const auto [begin, end] = top.spans[static_cast<std::size_t>(found - top.keys.begin())];
            result[key] = Json::parse(text.substr(begin, end - begin));
        }
    }
    return result;
}

// Elements `first` .. `first + count` of the array entry `key` (fewer at its end) and how many it has in all: a test
// of a long list is several tests, each reading its own part.
inline Json load_slice(const std::string& name, const char* key, std::size_t first, std::size_t count,
                       std::size_t& total) {
    const std::string text = read_text(name);
    const std::size_t open = text.find('{');
    EXPECT_NE(open, std::string::npos) << "cannot read migration/reference/" << name << " from " RETREAT_REFERENCE_DIR;
    if (open == std::string::npos) {
        total = 0;
        return Json::array();
    }
    const Children top = children_of(text, open);
    const auto found = std::ranges::find(top.keys, std::string(key));
    EXPECT_NE(found, top.keys.end()) << name << " has no entry " << key;
    Json result = Json::array();
    total = 0;
    if (found == top.keys.end()) {
        return result;
    }
    const auto [begin, end] = top.spans[static_cast<std::size_t>(found - top.keys.begin())];
    const std::string array = text.substr(begin, end - begin);
    const Children items = children_of(array, 0);
    total = items.spans.size();
    for (std::size_t at = first; at < total && at < first + count; ++at) {
        result.push_back(
            Json::parse(array.substr(items.spans[at].first, items.spans[at].second - items.spans[at].first)));
    }
    return result;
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
