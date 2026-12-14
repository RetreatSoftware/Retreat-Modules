#include "retreat_manifest/semver.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <format>

namespace retreat::modules_manifest {
namespace {

[[nodiscard]] std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) {
        text.remove_suffix(1);
    }
    return text;
}

// One number of a version: digits only, no leading zero (except "0").
[[nodiscard]] std::expected<std::uint64_t, SemverError> parse_number(std::string_view text) {
    std::uint64_t value = 0;
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto [stopped, error] = std::from_chars(begin, end, value);
    if (text.empty() || error != std::errc{} || stopped != end || (text.size() > 1 && text.front() == '0')) {
        return std::unexpected(SemverError{std::format("`{}` is not a version number", text)});
    }
    return value;
}

// The dot-separated numbers of "1", "1.2" or "1.2.3".
[[nodiscard]] std::expected<std::vector<std::uint64_t>, SemverError> parse_numbers(std::string_view text) {
    std::vector<std::uint64_t> numbers;
    while (true) {
        const std::size_t dot = text.find('.');
        const std::expected<std::uint64_t, SemverError> number = parse_number(text.substr(0, dot));
        if (!number) {
            return std::unexpected(number.error());
        }
        numbers.push_back(*number);
        if (dot == std::string_view::npos) {
            break;
        }
        text.remove_prefix(dot + 1);
    }
    if (numbers.size() > 3) {
        return std::unexpected(SemverError{"a version has at most three numbers"});
    }
    return numbers;
}

struct OperatorText {
    std::string_view text;
    Operator op;
};

// Two-character operators first, so ">=" is not read as ">".
constexpr std::array<OperatorText, 7> operator_texts{{{.text = ">=", .op = Operator::GreaterOrEqual},
                                                      {.text = "<=", .op = Operator::LessOrEqual},
                                                      {.text = "^", .op = Operator::Caret},
                                                      {.text = "~", .op = Operator::Tilde},
                                                      {.text = "=", .op = Operator::Exact},
                                                      {.text = ">", .op = Operator::Greater},
                                                      {.text = "<", .op = Operator::Less}}};

[[nodiscard]] std::expected<Comparator, SemverError> parse_comparator(std::string_view text) {
    Comparator comparator;
    for (const OperatorText& candidate : operator_texts) {
        if (text.starts_with(candidate.text)) {
            comparator.op = candidate.op;
            text.remove_prefix(candidate.text.size());
            break;
        }
    }
    const auto numbers = parse_numbers(trim(text));
    if (!numbers) {
        return std::unexpected(numbers.error());
    }
    comparator.major = (*numbers)[0];
    if (numbers->size() > 1) {
        comparator.minor = (*numbers)[1];
    }
    if (numbers->size() > 2) {
        comparator.patch = (*numbers)[2];
    }
    return comparator;
}

// -1, 0 or 1: the version against the comparator, looking only at the numbers the comparator names.
[[nodiscard]] int compare_named(const Version& version, const Comparator& comparator) {
    if (version.major != comparator.major) {
        return version.major < comparator.major ? -1 : 1;
    }
    if (comparator.minor && version.minor != *comparator.minor) {
        return version.minor < *comparator.minor ? -1 : 1;
    }
    if (comparator.patch && version.patch != *comparator.patch) {
        return version.patch < *comparator.patch ? -1 : 1;
    }
    return 0;
}

[[nodiscard]] bool matches_one(const Version& version, const Comparator& comparator) {
    const int order = compare_named(version, comparator);
    switch (comparator.op) {
        case Operator::Exact:
            return order == 0;
        case Operator::Greater:
            return order > 0;
        case Operator::GreaterOrEqual:
            return order >= 0;
        case Operator::Less:
            return order < 0;
        case Operator::LessOrEqual:
            return order <= 0;
        case Operator::Tilde:
            // The named major and minor stay; the patch may only grow.
            return version.major == comparator.major && (!comparator.minor || version.minor == *comparator.minor) &&
                   order >= 0;
        case Operator::Caret:
            if (version.major != comparator.major || order < 0) {
                return false;
            }
            if (comparator.major > 0 || !comparator.minor) {
                return true;
            }
            if (version.minor != *comparator.minor) {
                return false;
            }
            // 0.x: the minor stays; 0.0.x: the patch stays too.
            return *comparator.minor > 0 || !comparator.patch || version.patch == *comparator.patch;
    }
    return false;
}

[[nodiscard]] std::string_view operator_text(Operator op) {
    for (const OperatorText& candidate : operator_texts) {
        if (candidate.op == op) {
            return candidate.text;
        }
    }
    return "";
}

}  // namespace

std::expected<Version, SemverError> Version::parse(std::string_view text) {
    const auto numbers = parse_numbers(text);
    if (!numbers) {
        return std::unexpected(numbers.error());
    }
    if (numbers->size() != 3) {
        return std::unexpected(SemverError{std::format("`{}` is not MAJOR.MINOR.PATCH", text)});
    }
    return Version{.major = (*numbers)[0], .minor = (*numbers)[1], .patch = (*numbers)[2]};
}

std::string Version::to_text() const {
    return std::format("{}.{}.{}", major, minor, patch);
}

std::expected<VersionReq, SemverError> VersionReq::parse(std::string_view text) {
    VersionReq requirement;
    while (true) {
        const std::size_t comma = text.find(',');
        const auto comparator = parse_comparator(trim(text.substr(0, comma)));
        if (!comparator) {
            return std::unexpected(comparator.error());
        }
        requirement.comparators_.push_back(*comparator);
        if (comma == std::string_view::npos) {
            return requirement;
        }
        text.remove_prefix(comma + 1);
    }
}

bool VersionReq::matches(const Version& version) const {
    for (const Comparator& comparator : comparators_) {
        if (!matches_one(version, comparator)) {
            return false;
        }
    }
    return true;
}

std::string VersionReq::to_text() const {
    std::string text;
    for (const Comparator& comparator : comparators_) {
        if (!text.empty()) {
            text += ", ";
        }
        text += std::format("{}{}", operator_text(comparator.op), comparator.major);
        if (comparator.minor) {
            text += std::format(".{}", *comparator.minor);
        }
        if (comparator.patch) {
            text += std::format(".{}", *comparator.patch);
        }
    }
    return text;
}

}  // namespace retreat::modules_manifest
