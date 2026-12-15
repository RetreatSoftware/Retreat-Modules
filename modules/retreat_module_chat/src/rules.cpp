// The chat's pure rules: what a typed line means, who hears local speech, the rate limit, how a line reads and how
// lines wrap into HUD rows.
#include <algorithm>
#include <format>
#include <utility>

#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_module_chat/module.hpp"

namespace retreat::modules_chat {

namespace {

[[nodiscard]] bool is_space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

[[nodiscard]] std::string_view trimmed(std::string_view text) {
    while (!text.empty() && is_space(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && is_space(text.back())) {
        text.remove_suffix(1);
    }
    return text;
}

struct Split {
    std::string_view word;
    std::string_view rest;
};

[[nodiscard]] Split split_first_word(std::string_view text) {
    const auto space = text.find(' ');
    if (space == std::string_view::npos) {
        return {.word = text, .rest = {}};
    }
    return {.word = text.substr(0, space), .rest = trimmed(text.substr(space + 1))};
}

[[nodiscard]] std::unexpected<std::string> refusal(const char* why) {
    return std::unexpected(std::string(why));
}

[[nodiscard]] bool starts_character(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
}

[[nodiscard]] std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(std::ranges::count_if(text, starts_character));
}

// The bytes of the first `count` characters of `text`.
[[nodiscard]] std::size_t bytes_of(std::string_view text, std::size_t count) {
    std::size_t seen = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (starts_character(text[i]) && seen++ == count) {
            return i;
        }
    }
    return text.size();
}

}  // namespace

std::size_t ChatConfig::row_chars() const {
    return static_cast<std::size_t>(engine_api::hud_text_width / (font_size * engine_api::ui_font_advance));
}

std::expected<Said, std::string> parse_said(std::string_view line) {
    line = trimmed(line);
    if (line.empty()) {
        return refusal("say something");
    }
    if (line.front() != '/') {
        return Said{.channel = ChatChannel::World, .name = {}, .text = std::string(line)};
    }
    const Split first = split_first_word(line);
    std::string word(first.word);
    for (char& c : word) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    ChatChannel channel = ChatChannel::World;
    if (word == "/w" || word == "/whisper") {
        const Split target = split_first_word(first.rest);
        if (target.word.empty() || target.rest.empty()) {
            return refusal("whisper as /w <name> <text>");
        }
        return Said{
            .channel = ChatChannel::Whisper, .name = std::string(target.word), .text = std::string(target.rest)};
    }
    if (word == "/p" || word == "/party") {
        channel = ChatChannel::Party;
    } else if (word == "/l" || word == "/local") {
        channel = ChatChannel::Local;
    } else if (word != "/world" && word != "/g") {
        return std::unexpected(std::format("unknown channel {} (use /w <name>, /p, /l or /world)", word));
    }
    if (first.rest.empty()) {
        return refusal("say something");
    }
    return Said{.channel = channel, .name = {}, .text = std::string(first.rest)};
}

bool hears_local(const std::optional<std::string>& speaker_area, coresdk_math::Vec3 speaker,
                 const std::optional<std::string>& listener_area, coresdk_math::Vec3 listener, float radius) {
    const float dx = speaker.x - listener.x;
    const float dz = speaker.z - listener.z;
    return speaker_area == listener_area && dx * dx + dz * dz <= radius * radius;
}

bool rate_allows(std::span<const std::uint64_t> sent, std::uint64_t now, std::uint64_t window, std::size_t max) {
    const auto recent =
        std::ranges::count_if(sent, [&](std::uint64_t tick) { return (now > tick ? now - tick : 0) < window; });
    return std::cmp_less(recent, max);
}

std::string line_text(const ChatLine& line) {
    switch (line.channel) {
        case ChatChannel::World:
            return std::format("[World] {}: {}", line.name, line.text);
        case ChatChannel::Local:
            return std::format("[Local] {}: {}", line.name, line.text);
        case ChatChannel::Party:
            return std::format("[Party] {}: {}", line.name, line.text);
        case ChatChannel::Whisper:
            return std::format("[{} {}] {}", line.outgoing ? "To" : "From", line.name, line.text);
        case ChatChannel::System:
            break;
    }
    return std::format("[System] {}", line.text);
}

engine_api::SrgbColor channel_color(ChatChannel channel) {
    switch (channel) {
        case ChatChannel::World:
            return {0.95F, 0.95F, 0.95F};
        case ChatChannel::Local:
            return {0.75F, 0.9F, 1.0F};
        case ChatChannel::Party:
            return {0.55F, 0.95F, 0.55F};
        case ChatChannel::Whisper:
            return {1.0F, 0.6F, 0.95F};
        case ChatChannel::System:
            break;
    }
    return {1.0F, 0.85F, 0.35F};
}

std::vector<std::string> wrap(std::string_view text, std::size_t width) {
    width = std::max<std::size_t>(width, 1);
    std::vector<std::string> rows;
    std::string row;
    std::size_t start = 0;
    while (true) {
        const std::size_t space = text.find(' ', start);
        std::string_view word = text.substr(start, space == std::string_view::npos ? space : space - start);
        while (true) {
            const std::size_t used = characters(row);
            const std::size_t gap = used > 0 ? 1 : 0;
            if (used + gap + characters(word) <= width) {
                if (gap == 1) {
                    row += ' ';
                }
                row += word;
                break;
            }
            if (used > 0) {
                rows.push_back(std::exchange(row, {}));
                continue;
            }
            // A word longer than a row is cut.
            const std::size_t cut = bytes_of(word, width);
            rows.emplace_back(word.substr(0, cut));
            word.remove_prefix(cut);
        }
        if (space == std::string_view::npos) {
            break;
        }
        start = space + 1;
    }
    if (!row.empty() || rows.empty()) {
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<ShownRow> shown_rows(std::span<const ChatLine> lines, std::size_t width, std::size_t rows) {
    std::vector<ShownRow> all;
    for (const ChatLine& line : lines) {
        for (std::string& text : wrap(line_text(line), width)) {
            all.push_back(ShownRow{.text = std::move(text), .channel = line.channel});
        }
    }
    if (all.size() > rows) {
        all.erase(all.begin(), all.end() - static_cast<std::ptrdiff_t>(rows));
    }
    return all;
}

std::string chat_log_name(const gameplay_api::CharacterId& character) {
    return "chat_" + character.value;
}

std::string chat_row_widget(std::size_t n) {
    return std::format("chat_row_{:02}", n);
}

}  // namespace retreat::modules_chat
