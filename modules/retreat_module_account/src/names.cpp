#include <format>

#include "retreat_module_account/module.hpp"

namespace retreat::modules_account {

namespace {

[[nodiscard]] bool is_ascii_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

[[nodiscard]] bool is_ascii_digit(char c) {
    return c >= '0' && c <= '9';
}

// Unicode scalar values in `text` (the Rust build counted `chars()`): every byte that is not a UTF-8 continuation byte.
[[nodiscard]] std::size_t count_characters(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) & 0xC0U) != 0x80U) {
            count += 1;
        }
    }
    return count;
}

}  // namespace

std::optional<std::string> name_problem(std::string_view name, const NameLength& length) {
    const std::size_t count = count_characters(name);
    if (count < length.shortest || count > length.longest) {
        return std::format("a name has {} to {} letters or digits; `{}` has {}", length.shortest, length.longest, name,
                           count);
    }
    for (const char c : name) {
        if (!is_ascii_letter(c) && !is_ascii_digit(c)) {
            return std::format("a name has only letters A-Z and digits; `{}` has other characters", name);
        }
    }
    if (!is_ascii_letter(name.front())) {
        return std::format("a name starts with a letter; `{}` does not", name);
    }
    return std::nullopt;
}

gameplay_api::AccountId account_id_for_login(std::string_view name) {
    std::string lower(name);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return gameplay_api::AccountId{.value = std::move(lower)};
}

}  // namespace retreat::modules_account
