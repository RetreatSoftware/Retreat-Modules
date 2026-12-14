// The part of Cargo's semver that `engine_api` needs: versions MAJOR.MINOR.PATCH and requirements made of
// comparators `^ ~ = > >= < <=` (a bare version means `^`), joined with commas. Wildcards, pre-release and build
// metadata are refused with an error: no engine release has them, and supporting them means porting all of Cargo's
// matching rules.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace retreat::modules_manifest {

struct SemverError {
    std::string message;
};

struct Version {
    std::uint64_t major = 0;
    std::uint64_t minor = 0;
    std::uint64_t patch = 0;

    auto operator<=>(const Version&) const = default;

    // Exactly three numbers, e.g. "0.1.0".
    [[nodiscard]] static std::expected<Version, SemverError> parse(std::string_view text);
    [[nodiscard]] std::string to_text() const;
};

enum class Operator : std::uint8_t { Caret, Tilde, Exact, Greater, GreaterOrEqual, Less, LessOrEqual };

struct Comparator {
    Operator op = Operator::Caret;
    std::uint64_t major = 0;
    std::optional<std::uint64_t> minor{};
    std::optional<std::uint64_t> patch{};

    bool operator==(const Comparator&) const = default;
};

class VersionReq {
public:
    [[nodiscard]] static std::expected<VersionReq, SemverError> parse(std::string_view text);
    // Every comparator holds.
    [[nodiscard]] bool matches(const Version& version) const;
    // As Cargo prints it: "0.1" becomes "^0.1".
    [[nodiscard]] std::string to_text() const;

    bool operator==(const VersionReq&) const = default;

private:
    std::vector<Comparator> comparators_{};
};

}  // namespace retreat::modules_manifest
