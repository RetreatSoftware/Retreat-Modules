// Chat (port of `crates/retreat_module_chat`; crawler plan, phase 5): text between players. World, local (nearby),
// party and whisper channels; every channel works everywhere, also inside dungeons (decided with the user).
//
// - **Speaking:** the chat field (panel `chat`; Enter focuses it, action `chat_focus`) runs `chat.say <text>`:
//   `/w <name> <text>` whispers, `/p` speaks to the party, `/l` nearby, `/world` to the world, plain text to the world
//   (`parse_said`). Scripts and buttons may name a channel: `chat.world|local|party <text...>`,
//   `chat.whisper <name> <text...>`. Requests follow the crawler's routing rule (the server decides for the sender).
// - **Who receives a line** (the server): world: every character playing in this world; local: characters in the
//   speaker's area within `ChatConfig::local_radius` (`hears_local`); party: the members of the speaker's party
//   (refused outside a party); whisper: the named playing character and the speaker ("To Bob").
// - **Privacy:** each character's lines are its own `ChatLog` on `chat_<character>`, private to its player
//   (`NetPrivateTo`, kept current every tick), holding the last `ChatConfig::log_lines` (fewer when the lines are so
//   long that the log would not fit one network value).
// - **Rate limit:** at most `ChatConfig::max_lines` lines per `window_seconds` per character (`rate_allows`); a
//   refusal is a `[System]` line in the speaker's own log, never an error, except without a playing character.
// - **Showing:** the newest lines, wrapped to the HUD's width, as `ChatConfig::shown_rows` text rows at the bottom
//   left (`chat_row_<nn>`, the newest lowest). They step aside while item windows are open.
// - **Sound:** `ChatConfig::line_sound` (default none), heard by the player whose log a line from someone else (or a
//   `[System]` line) reaches; the player's own lines are silent.
//
// Assertions (this machine's player): `assert.chat_line <text...>`, `assert.chat_no_line <text...>`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_coresdk_math/vec3.hpp"
#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/ui_color.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/sound.hpp"

namespace retreat::modules_chat {

// The most characters the chat field holds.
inline constexpr std::size_t chat_field_chars = 100;

// Placeholder numbers (insert before installing to change them).
struct ChatConfig {
    // How far local speech carries (metres, same area).
    float local_radius = 30.0F;
    // At most this many lines per character in `window_seconds`.
    std::size_t max_lines = 5;
    float window_seconds = 10.0F;
    // The longest line (characters).
    std::size_t max_chars = chat_field_chars;
    // How many lines each character's log keeps.
    std::size_t log_lines = 6;
    // How many HUD rows show the newest lines.
    std::size_t shown_rows = 7;
    // Font size of the rows.
    float font_size = 16.0F;
    // A new line from someone else in the player's log, heard by that player (none: silent).
    std::optional<gameplay_api::SoundCue> line_sound{};

    // How many characters fit in one HUD row.
    [[nodiscard]] std::size_t row_chars() const;
};

// Where a line goes. `Whisper` is one player by name; `System` is the game telling this player something.
enum class ChatChannel : std::uint8_t { World, Local, Party, Whisper, System };

// One line in a player's chat log.
struct ChatLine {
    // Grows with every line of this log.
    std::uint32_t serial = 0;
    ChatChannel channel = ChatChannel::World;
    // The speaker; for a whisper this player sent, the one it went to; empty for the system.
    std::string name;
    std::string text;
    // A whisper this player sent (shown "To Bob").
    bool outgoing = false;

    static void net_fields(auto& self, auto&& field) {
        field("serial", self.serial);
        field("channel", self.channel);
        field("name", self.name);
        field("text", self.text);
        field("outgoing", self.outgoing);
    }
    [[nodiscard]] bool operator==(const ChatLine&) const = default;
};

// A character's chat lines (on `chat_<character>`; shared, private to its player).
struct ChatLog {
    gameplay_api::CharacterId character;
    // Oldest first.
    std::vector<ChatLine> lines;
    // The serial of the next line.
    std::uint32_t next_serial = 1;

    static constexpr engine_api::NetStateInfo net{.id = "chat.log"};
    static void net_fields(auto& self, auto&& field) {
        field("character", self.character);
        field("lines", self.lines);
        field("next_serial", self.next_serial);
    }
    [[nodiscard]] bool operator==(const ChatLog&) const = default;
};

// What a line typed into the chat field asks for: `channel` World, Local, Party or Whisper (`name` is the target).
struct Said {
    ChatChannel channel = ChatChannel::World;
    std::string name;
    std::string text;

    [[nodiscard]] bool operator==(const Said&) const = default;
};

// Reads a typed line: `/w <name> <text>` (or `/whisper`) whispers, `/p` (`/party`) speaks to the party, `/l`
// (`/local`) nearby, `/world` (`/g`) to the world; anything else goes to the world. Pure.
[[nodiscard]] std::expected<Said, std::string> parse_said(std::string_view line);
// Whether a listener hears local speech from the speaker: same area, within `radius` metres horizontally. An empty
// area name means "no area". Pure.
[[nodiscard]] bool hears_local(const std::optional<std::string>& speaker_area, coresdk_math::Vec3 speaker,
                               const std::optional<std::string>& listener_area, coresdk_math::Vec3 listener,
                               float radius);
// Whether one more line may be sent at tick `now` when lines were sent at `sent` ticks: at most `max` in the last
// `window` ticks. Pure.
[[nodiscard]] bool rate_allows(std::span<const std::uint64_t> sent, std::uint64_t now, std::uint64_t window,
                               std::size_t max);
// How a line reads: `[World] Ada: hi`, `[From Ada] hi`, `[To Bob] hi`, `[System] ...`. Pure.
[[nodiscard]] std::string line_text(const ChatLine& line);
// The color of a channel's lines.
[[nodiscard]] engine_api::SrgbColor channel_color(ChatChannel channel);
// Cuts `text` into rows of at most `width` characters, at spaces where it can. Pure.
[[nodiscard]] std::vector<std::string> wrap(std::string_view text, std::size_t width);
// One HUD row of the chat.
struct ShownRow {
    std::string text;
    ChatChannel channel = ChatChannel::World;
    [[nodiscard]] bool operator==(const ShownRow&) const = default;
};
// The last `rows` HUD rows of `lines` (each wrapped to `width` characters), oldest first. Pure.
[[nodiscard]] std::vector<ShownRow> shown_rows(std::span<const ChatLine> lines, std::size_t width, std::size_t rows);

// The entity name of a character's chat log.
[[nodiscard]] std::string chat_log_name(const gameplay_api::CharacterId& character);
// The HUD widget of row `n`: 1 is the lowest (zero-padded, so bottom widgets stack in row order).
[[nodiscard]] std::string chat_row_widget(std::size_t n);

// Adds the chat and the `chat.*` commands.
void install_chat(engine_api::App& app);

}  // namespace retreat::modules_chat
