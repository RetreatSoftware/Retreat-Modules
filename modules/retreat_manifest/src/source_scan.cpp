#include "retreat_manifest/source_scan.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>

namespace retreat::modules_manifest {
namespace {

[[nodiscard]] bool is_word(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// The index one past the literal that starts at `start` (a `"`, a `'` or the `R` of a raw string), or nothing when
// no literal starts there. An unterminated literal ends at the end of the text.
[[nodiscard]] std::optional<std::size_t> literal_end(std::string_view code, std::size_t start) {
    const char first = code[start];
    // Almost every character starts nothing: say so before any work (this runs for every character of every module
    // source, and a debug build of it was a third of a second for the biggest module).
    if (first != '"' && first != '\'' && first != 'R') {
        return std::nullopt;
    }
    if (first == 'R' && start + 1 < code.size() && code[start + 1] == '"') {
        const std::size_t open = code.find('(', start + 2);
        if (open == std::string_view::npos) {
            return code.size();
        }
        const std::string close = ")" + std::string(code.substr(start + 2, open - start - 2)) + "\"";
        const std::size_t found = code.find(close, open + 1);
        return found == std::string_view::npos ? code.size() : found + close.size();
    }
    // A `'` after a digit or letter of a number is a digit separator (1'000), not a character literal.
    const bool is_prefix = start > 0 && (code[start - 1] == 'L' || code[start - 1] == 'u' || code[start - 1] == 'U' ||
                                         (start > 1 && code.substr(start - 2, 2) == "u8"));
    const bool is_separator = first == '\'' && start > 0 && is_word(code[start - 1]) && !is_prefix;
    if ((first != '"' && first != '\'') || is_separator) {
        return std::nullopt;
    }
    for (std::size_t i = start + 1; i < code.size(); ++i) {
        if (code[i] == '\\') {
            ++i;
        } else if (code[i] == first) {
            return i + 1;
        }
    }
    return code.size();
}

[[nodiscard]] std::size_t skip_space(std::string_view code, std::size_t i) {
    while (i < code.size() && (code[i] == ' ' || code[i] == '\t' || code[i] == '\r' || code[i] == '\n')) {
        ++i;
    }
    return i;
}

// The index of the `)` that closes the call whose body starts at `start`.
[[nodiscard]] std::size_t matching_paren(std::string_view code, std::size_t start) {
    int depth = 1;
    std::size_t i = start;
    while (i < code.size()) {
        if (const std::optional<std::size_t> end = literal_end(code, i)) {
            i = *end;
            continue;
        }
        if (code[i] == '(') {
            ++depth;
        } else if (code[i] == ')') {
            --depth;
            if (depth == 0) {
                return i;
            }
        }
        ++i;
    }
    return code.size();
}

// The word before `position`, skipping spaces.
[[nodiscard]] std::string_view word_before(std::string_view code, std::size_t position) {
    std::size_t end = position;
    while (end > 0 &&
           (code[end - 1] == ' ' || code[end - 1] == '\n' || code[end - 1] == '\r' || code[end - 1] == '\t')) {
        --end;
    }
    std::size_t start = end;
    while (start > 0 && is_word(code[start - 1])) {
        --start;
    }
    return code.substr(start, end - start);
}

// The word before a name, skipping the `a::b::` that qualifies it.
[[nodiscard]] std::string_view word_before_qualified(std::string_view code, std::size_t position) {
    while (position >= 2 && code.substr(position - 2, 2) == "::") {
        position -= 2;
        while (position > 0 && is_word(code[position - 1])) {
            --position;
        }
    }
    return word_before(code, position);
}

struct Call {
    std::size_t name_at = 0;
    std::size_t body_start = 0;
    std::size_t body_end = 0;
};

// Every `name(` outside literals that is not part of a longer identifier.
[[nodiscard]] std::vector<Call> calls_of(std::string_view code, std::string_view name) {
    std::vector<Call> calls;
    std::size_t i = 0;
    while (i < code.size()) {
        if (const std::optional<std::size_t> end = literal_end(code, i)) {
            i = *end;
            continue;
        }
        if (code[i] == name.front() && code.substr(i).starts_with(name) && (i == 0 || !is_word(code[i - 1]))) {
            const std::size_t open = skip_space(code, i + name.size());
            if (open < code.size() && code[open] == '(') {
                calls.push_back(Call{.name_at = i, .body_start = open + 1, .body_end = matching_paren(code, open + 1)});
                i = open + 1;
                continue;
            }
        }
        ++i;
    }
    return calls;
}

// The contents of the string literal that starts at `start` (`"`), with escapes resolved to the escaped character.
[[nodiscard]] std::string unquote(std::string_view code, std::size_t start) {
    std::string value;
    for (std::size_t i = start + 1; i < code.size() && code[i] != '"'; ++i) {
        if (code[i] == '\\' && i + 1 < code.size()) {
            ++i;
        }
        value += code[i];
    }
    return value;
}

[[nodiscard]] std::optional<std::string> first_literal(std::string_view body, std::size_t from) {
    const std::size_t quote = body.find('"', from);
    if (quote == std::string_view::npos) {
        return std::nullopt;
    }
    return unquote(body, quote);
}

// Where the second argument of a call body starts.
[[nodiscard]] std::optional<std::size_t> second_argument(std::string_view body) {
    int depth = 0;
    std::size_t i = 0;
    while (i < body.size()) {
        if (const std::optional<std::size_t> end = literal_end(body, i)) {
            i = *end;
            continue;
        }
        const char c = body[i];
        if (c == '(' || c == '{' || c == '[') {
            ++depth;
        } else if (c == ')' || c == '}' || c == ']') {
            --depth;
        } else if (c == ',' && depth == 0) {
            return skip_space(body, i + 1);
        }
        ++i;
    }
    return std::nullopt;
}

// The position after `.id =` or `.id{`, when the body has a designated `id`.
[[nodiscard]] std::optional<std::size_t> designated_id(std::string_view body) {
    std::size_t i = 0;
    while (i < body.size()) {
        if (const std::optional<std::size_t> end = literal_end(body, i)) {
            i = *end;
            continue;
        }
        if (body.substr(i).starts_with(".id") && (i + 3 >= body.size() || !is_word(body[i + 3]))) {
            const std::size_t next = skip_space(body, i + 3);
            if (next < body.size() && (body[next] == '=' || body[next] == '{')) {
                return skip_space(body, next + 1);
            }
        }
        ++i;
    }
    return std::nullopt;
}

}  // namespace

std::string strip_comments(std::string_view source) {
    std::string out;
    out.reserve(source.size());
    std::size_t i = 0;
    while (i < source.size()) {
        if (const std::optional<std::size_t> end = literal_end(source, i)) {
            out += source.substr(i, *end - i);
            i = *end;
        } else if (source[i] == '/' && source.substr(i).starts_with("//")) {
            i = std::min(source.find('\n', i), source.size());
        } else if (source[i] == '/' && source.substr(i).starts_with("/*")) {
            const std::size_t close = source.find("*/", i + 2);
            i = close == std::string_view::npos ? source.size() : close + 2;
            out += ' ';
        } else {
            out += source[i];
            ++i;
        }
    }
    return out;
}

Registrations registered_commands(std::string_view source) {
    const std::string code = strip_comments(source);
    Registrations found;
    for (const Call& call : calls_of(code, "register_command")) {
        // `void register_command(App& app, ...)` is a declaration, not a registration.
        if (word_before(code, call.name_at) == "void") {
            continue;
        }
        const std::string_view body = std::string_view(code).substr(call.body_start, call.body_end - call.body_start);
        const std::optional<std::size_t> id = second_argument(body);
        if (id && *id < body.size() && body[*id] == '"') {
            found.ids.push_back(unquote(body, *id));
        } else {
            ++found.unreadable;
        }
    }
    return found;
}

Registrations registered_actions(std::string_view source) {
    const std::string code = strip_comments(source);
    Registrations found;
    for (const Call& call : calls_of(code, "register_action")) {
        if (word_before(code, call.name_at) == "void") {
            continue;
        }
        const std::string_view body = std::string_view(code).substr(call.body_start, call.body_end - call.body_start);
        std::optional<std::string> id;
        if (const std::optional<std::size_t> at = designated_id(body)) {
            if (*at < body.size() && body[*at] == '"') {
                id = unquote(body, *at);
            }
        } else {
            id = first_literal(body, 0);
        }
        if (id) {
            found.ids.push_back(*id);
        } else {
            ++found.unreadable;
        }
    }
    return found;
}

bool defines_function(std::string_view source, std::string_view name) {
    const std::string code = strip_comments(source);
    return std::ranges::any_of(calls_of(code, name), [&code](const Call& call) {
        if (word_before_qualified(code, call.name_at) != "void" || call.body_end >= code.size()) {
            return false;
        }
        std::size_t next = skip_space(code, call.body_end + 1);
        if (std::string_view(code).substr(next).starts_with("noexcept")) {
            next = skip_space(code, next + std::string_view("noexcept").size());
        }
        return next < code.size() && code[next] == '{';
    });
}

}  // namespace retreat::modules_manifest
