#include "retreat_manifest/dependencies.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>

#include "retreat_manifest/source_scan.hpp"

namespace retreat::modules_manifest {
namespace {

// The libraries by CMake target; the include folder of each has the same name. `engine_store` and `engine_nav` are
// where C++ keeps what the Rust `retreat_engine_api` held (server records, the navigation grid), and `nlohmann_json`
// is the port of the Rust rule's `serde`. `engine_assets` is where C++ keeps meshes and materials, which a Rust module
// took from Bevy; `engine_gpu` holds their filter and colour types.
constexpr std::array<std::string_view, 11> module_allowed{
    "retreat_combat_kit", "retreat_coresdk_math",  "retreat_coresdk_rng",  "retreat_engine_api",
    "retreat_engine_nav", "retreat_engine_store",  "retreat_gameplay_api", "retreat_weapon_kit",
    "nlohmann_json",      "retreat_engine_assets", "retreat_engine_gpu"};
constexpr std::array<std::string_view, 6> contract_allowed{"retreat_coresdk_math", "retreat_coresdk_rng",
                                                           "retreat_engine_api",   "retreat_engine_nav",
                                                           "retreat_engine_store", "nlohmann_json"};
constexpr std::array<std::string_view, 7> library_allowed{
    "retreat_coresdk_math", "retreat_coresdk_rng",  "retreat_engine_api", "retreat_engine_nav",
    "retreat_engine_store", "retreat_gameplay_api", "nlohmann_json"};
constexpr std::array<std::string_view, 3> test_only{"retreat_engine_core", "retreat_engine_net",
                                                    "retreat_engine_netcore"};
constexpr std::array<std::string_view, 1> contracts{"retreat_gameplay_api"};
constexpr std::array<std::string_view, 2> libraries{"retreat_combat_kit", "retreat_weapon_kit"};

[[nodiscard]] std::string joined(std::span<const std::string_view> names) {
    std::string text;
    for (const std::string_view name : names) {
        text += text.empty() ? "" : ", ";
        text += name;
    }
    return text;
}

[[nodiscard]] Problem refused(std::string_view who, std::string_view used, std::string_view where,
                              std::span<const std::string_view> allowed) {
    return Problem{
        .module = std::string(who),
        .message = std::format("depends on `{}` ({}), which is not allowed; allowed: {}. Modules never depend on each "
                               "other: put shared types in a contract library",
                               used, where, joined(allowed))};
}

[[nodiscard]] bool is_allowed(std::string_view name, std::string_view who, std::span<const std::string_view> allowed) {
    return name == who || std::ranges::find(allowed, name) != allowed.end();
}

// Without `# ...` line comments and `#[[ ... ]]` bracket comments.
[[nodiscard]] std::string strip_cmake_comments(std::string_view text) {
    std::string out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text.substr(i).starts_with("#[[")) {
            const std::size_t close = text.find("]]", i + 3);
            i = close == std::string_view::npos ? text.size() : close + 2;
        } else if (text[i] == '#') {
            i = std::min(text.find('\n', i), text.size());
        } else {
            out += text[i];
            ++i;
        }
    }
    return out;
}

// CMake command names ignore case.
[[nodiscard]] std::string lowercase(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

[[nodiscard]] std::vector<std::string_view> words_of(std::string_view text) {
    constexpr std::string_view spaces = " \t\r\n";
    std::vector<std::string_view> words;
    std::size_t start = text.find_first_not_of(spaces);
    while (start != std::string_view::npos) {
        const std::size_t end = std::min(text.find_first_of(spaces, start), text.size());
        words.push_back(text.substr(start, end - start));
        start = text.find_first_not_of(spaces, end);
    }
    return words;
}

}  // namespace

std::span<const std::string_view> module_dependencies() {
    return module_allowed;
}

std::span<const std::string_view> contract_dependencies() {
    return contract_allowed;
}

std::span<const std::string_view> library_dependencies() {
    return library_allowed;
}

std::span<const std::string_view> test_only_dependencies() {
    return test_only;
}

std::span<const std::string_view> contract_crates() {
    return contracts;
}

std::span<const std::string_view> library_crates() {
    return libraries;
}

std::vector<Problem> check_link_libraries(std::string_view who, std::string_view cmake_text,
                                          std::span<const std::string_view> allowed) {
    constexpr std::string_view call = "target_link_libraries";
    const std::string code = strip_cmake_comments(cmake_text);
    const std::string folded = lowercase(code);
    std::vector<Problem> problems;
    if (code.find("../retreat_") != std::string::npos) {
        problems.push_back(refused(who, "../retreat_...", "a path into another library folder", allowed));
    }
    for (std::size_t at = folded.find(call); at != std::string::npos; at = folded.find(call, at + 1)) {
        const std::size_t open = folded.find_first_not_of(" \t\r\n", at + call.size());
        if (open == std::string::npos || folded[open] != '(') {
            continue;
        }
        const std::size_t start = open + 1;
        const std::size_t end = std::min(code.find(')', start), code.size());
        const std::vector<std::string_view> words = words_of(std::string_view(code).substr(start, end - start));
        // The first word is the target being linked.
        for (std::size_t i = 1; i < words.size(); ++i) {
            std::string_view name = words[i];
            if (name == "PRIVATE" || name == "PUBLIC" || name == "INTERFACE" || name.starts_with("GTest::")) {
                continue;
            }
            name = name.substr(0, name.find("::"));
            const bool for_a_test = words.front().ends_with("_test") && std::ranges::contains(test_only, name);
            if (!for_a_test && !is_allowed(name, who, allowed)) {
                problems.push_back(refused(who, words[i], "target_link_libraries", allowed));
            }
        }
    }
    return problems;
}

std::vector<Problem> check_includes(std::string_view who, std::string_view source,
                                    std::span<const std::string_view> allowed) {
    constexpr std::string_view directive = "include";
    const std::string code = strip_comments(source);
    std::vector<Problem> problems;
    for (std::size_t at = code.find(directive); at != std::string::npos; at = code.find(directive, at + 1)) {
        // `#include` and `#  include`; any other `include` is not a directive.
        const std::size_t before = at == 0 ? std::string::npos : code.find_last_not_of(" \t", at - 1);
        if (before == std::string::npos || code[before] != '#') {
            continue;
        }
        const std::size_t open = code.find_first_not_of(" \t", at + directive.size());
        if (open == std::string::npos || (code[open] != '"' && code[open] != '<')) {
            continue;
        }
        const std::size_t close = code.find(code[open] == '"' ? '"' : '>', open + 1);
        if (close == std::string::npos) {
            continue;
        }
        const std::string_view path = std::string_view(code).substr(open + 1, close - open - 1);
        if (path.find("..") != std::string_view::npos) {
            problems.push_back(refused(who, path, "a relative #include", allowed));
            continue;
        }
        const std::size_t slash = path.find('/');
        if (slash == std::string_view::npos) {
            continue;
        }
        std::string_view library = path.substr(0, slash);
        if (library == "gtest") {
            continue;
        }
        if (library == "nlohmann") {
            library = "nlohmann_json";
        }
        if (!is_allowed(library, who, allowed)) {
            problems.push_back(refused(who, path, "#include", allowed));
        }
    }
    return problems;
}

}  // namespace retreat::modules_manifest
