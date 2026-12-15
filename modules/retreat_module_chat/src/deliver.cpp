// `chat.*` requests, delivering lines into logs, keeping the logs and showing this machine's log.
#include <algorithm>
#include <expected>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_chat::detail {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandOutcome;
using api::CommandResult;
using api::Entity;
using api::World;
using gameplay_api::CharacterId;
using gameplay_api::PlayerId;
using gameplay_api::PlayingCharacter;

namespace {

// A playing body: its player, character, area and feet, and party.
struct Listener {
    PlayerId player;
    PlayingCharacter character;
    std::optional<std::string> area;
    gameplay_api::Vec3 feet{};
    std::optional<gameplay_api::PartyMember> party;
};

// Every playing body, by character id.
[[nodiscard]] std::vector<Listener> listeners(World& world) {
    const gameplay_api::CharacterSize size = world.resource<gameplay_api::CharacterSize>();
    std::vector<Listener> found;
    for (const Entity body : world.holders_of<PlayingCharacter>()) {
        if (world.has<api::RetiredEntity>(body) || world.has<api::RemovePhysicsBody>(body) ||
            !world.has<PlayerId>(body) || !world.has<api::Transform>(body)) {
            continue;
        }
        Listener listener{.player = world.get<PlayerId>(body),
                          .character = world.get<PlayingCharacter>(body),
                          .area = std::nullopt,
                          .feet = size.feet(world.get<api::Transform>(body).translation),
                          .party = std::nullopt};
        if (world.has<gameplay_api::InArea>(body)) {
            listener.area = world.get<gameplay_api::InArea>(body).area.value;
        }
        if (world.has<gameplay_api::PartyMember>(body)) {
            listener.party = world.get<gameplay_api::PartyMember>(body);
        }
        found.push_back(std::move(listener));
    }
    std::ranges::stable_sort(found, {}, [](const Listener& l) -> const std::string& { return l.character.id.value; });
    return found;
}

void set_private(World& world, Entity entity, PlayerId player) {
    if (!world.has<api::NetPrivateTo>(entity) || world.get<api::NetPrivateTo>(entity).client_id != player.value) {
        world.add<api::NetPrivateTo>(entity, api::NetPrivateTo{.client_id = player.value});
    }
}

// The log entity of `character` (made when missing), private to its player.
[[nodiscard]] Entity log_of(World& world, const CharacterId& character, PlayerId player) {
    const std::string name = chat_log_name(character);
    auto entity = gameplay_api::named_entity(world, name);
    if (!entity) {
        entity = world.spawn();
        if (const auto named = world.set_name(*entity, name); !named) {
            throw api::FatalError("chat: cannot name an entity `" + name + "`: " + named.error().message);
        }
        world.add<ChatLog>(*entity, ChatLog{.character = character, .lines = {}, .next_serial = 1});
    }
    set_private(world, *entity, player);
    return *entity;
}

// Bytes a log takes as a network value (net_state: 8 per number, 8 + length per text), with room to spare.
[[nodiscard]] std::size_t value_bytes(const ChatLog& log) {
    std::size_t bytes = 64 + 2 * log.character.value.size();
    for (const ChatLine& line : log.lines) {
        bytes += 33 + line.name.size() + line.text.size();
    }
    return bytes;
}

// Adds a line to a character's log (keeping the newest `log_lines` that fit one network value).
void add_line(World& world, const CharacterId& character, PlayerId player, ChatLine line) {
    constexpr std::size_t most_value_bytes = 960;
    const std::size_t keep = std::max<std::size_t>(world.resource<ChatConfig>().log_lines, 1);
    const Entity entity = log_of(world, character, player);
    auto& log = world.get<ChatLog>(entity);
    line.serial = log.next_serial;
    log.lines.push_back(std::move(line));
    ++log.next_serial;
    while (log.lines.size() > keep || (log.lines.size() > 1 && value_bytes(log) > most_value_bytes)) {
        log.lines.erase(log.lines.begin());
    }
}

// A refusal may repeat what the client typed: cut long ones, or the log would not fit one network value.
[[nodiscard]] std::string fitted(std::string why) {
    constexpr std::size_t most_bytes = 160;
    if (why.size() > most_bytes) {
        std::size_t end = most_bytes;
        while (end > 0 && (static_cast<unsigned char>(why[end]) & 0xC0U) == 0x80U) {
            --end;
        }
        why.resize(end);
        why += "...";
    }
    return why;
}

[[nodiscard]] std::size_t characters(const std::string& text) {
    return static_cast<std::size_t>(
        std::ranges::count_if(text, [](char c) { return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U; }));
}

[[nodiscard]] bool same_name(const std::string& a, const std::string& b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::ranges::equal(a, b, {}, lower, lower);
}

// Counts one line against the speaker's rate limit; false when it is over.
[[nodiscard]] bool count_line(World& world, const ChatConfig& config, const CharacterId& speaker) {
    const auto timestep = world.resource<const api::FixedTime>().timestep_ns();
    const std::uint64_t window = std::max(gameplay_api::ticks_from_seconds(config.window_seconds, timestep), 1U);
    auto& rates = world.resource<ChatRates>();
    const std::uint64_t now = rates.clock;
    std::vector<std::uint64_t>& sent = rates.sent[speaker.value];
    std::erase_if(sent, [&](std::uint64_t tick) { return now - tick >= window; });
    if (!rate_allows(sent, now, window, config.max_lines)) {
        return false;
    }
    sent.push_back(now);
    return true;
}

[[nodiscard]] std::expected<void, std::string> deliver(World& world, PlayerId player, const PlayingCharacter& speaker,
                                                       const std::expected<Said, std::string>& said) {
    if (!said) {
        return std::unexpected(said.error());
    }
    const ChatConfig config = world.resource<ChatConfig>();
    if (characters(said->text) > config.max_chars) {
        return std::unexpected(std::format("a line holds at most {} characters", config.max_chars));
    }
    if (!count_line(world, config, speaker.id)) {
        return std::unexpected(std::string("you are sending too fast; wait a moment"));
    }
    const std::vector<Listener> everyone = listeners(world);
    const auto me = std::ranges::find_if(everyone, [&](const Listener& l) { return l.character.id == speaker.id; });
    if (me == everyone.end()) {
        return std::unexpected(std::string("you are not playing a character"));
    }
    const auto line = [&](ChatChannel channel, std::string name, bool outgoing) {
        return ChatLine{
            .serial = 0, .channel = channel, .name = std::move(name), .text = said->text, .outgoing = outgoing};
    };
    if (said->channel == ChatChannel::Whisper) {
        const auto target =
            std::ranges::find_if(everyone, [&](const Listener& l) { return same_name(l.character.name, said->name); });
        if (target == everyone.end()) {
            return std::unexpected(std::format("nobody called {} is playing", said->name));
        }
        add_line(world, target->character.id, target->player, line(ChatChannel::Whisper, speaker.name, false));
        add_line(world, speaker.id, player, line(ChatChannel::Whisper, target->character.name, true));
        return {};
    }
    if (said->channel == ChatChannel::Party && !me->party) {
        return std::unexpected(std::string("you are not in a party"));
    }
    if (said->channel == ChatChannel::System) {
        return std::unexpected(std::string("that is not a channel"));
    }
    for (const Listener& listener : everyone) {
        const bool hears = said->channel == ChatChannel::World ||
                           (said->channel == ChatChannel::Local &&
                            hears_local(me->area, me->feet, listener.area, listener.feet, config.local_radius)) ||
                           (said->channel == ChatChannel::Party && gameplay_api::same_party(me->party, listener.party));
        if (hears) {
            add_line(world, listener.character.id, listener.player, line(said->channel, speaker.name, false));
        }
    }
    return {};
}

// Routes a channel request: sends `line` to the server from a client, decides it here otherwise (authoritative
// machine). Refusals become `[System]` lines.
[[nodiscard]] CommandResult request(World& world, const CommandArgs& args, std::string line,
                                    const std::expected<Said, std::string>& said) {
    if (!gameplay_api::route_request(world, std::move(line))) {
        return CommandOutcome::proceed();
    }
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto speaker = gameplay_api::playing_body(world, *player);
    if (!speaker) {
        return gameplay_api::refused(world, args, "you are not playing a character");
    }
    if (const auto done = deliver(world, *player, speaker->character, said); !done) {
        add_line(world, speaker->character.id, *player,
                 ChatLine{.serial = 0,
                          .channel = ChatChannel::System,
                          .name = {},
                          .text = fitted(done.error()),
                          .outgoing = false});
    }
    return CommandOutcome::proceed();
}

[[nodiscard]] std::expected<std::string, api::CommandError> text_of(const CommandArgs& args, std::size_t from) {
    std::string text;
    for (const std::string& word : args.rest(from)) {
        if (!text.empty()) {
            text += ' ';
        }
        text += word;
    }
    if (text.empty()) {
        return std::unexpected(args.failure("expected the text to say"));
    }
    return text;
}

[[nodiscard]] CommandResult to_channel(World& world, const CommandArgs& args, ChatChannel channel,
                                       const char* command) {
    const auto text = text_of(args, 0);
    if (!text) {
        return std::unexpected(text.error());
    }
    return request(world, args, std::format("{} {}", command, *text),
                   Said{.channel = channel, .name = {}, .text = *text});
}

[[nodiscard]] std::expected<std::vector<ChatLine>, api::CommandError> lines_or_fail(World& world,
                                                                                    const CommandArgs& args) {
    auto log = own_log(world);
    if (!log) {
        return std::unexpected(args.failure("this machine's player is not playing"));
    }
    std::optional<ChatLog>& found = *log;
    if (!found) {
        return std::vector<ChatLine>{};
    }
    return std::move(found->lines);
}

void check(const std::expected<void, std::string>& result) {
    if (!result) {
        throw api::FatalError("chat: " + result.error());
    }
}

}  // namespace

std::optional<std::optional<ChatLog>> own_log(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::nullopt;
    }
    const auto entity = gameplay_api::named_entity(world, chat_log_name(playing->character.id));
    if (!entity || !world.has<ChatLog>(*entity)) {
        return std::optional<ChatLog>{};
    }
    return std::optional<ChatLog>{world.get<ChatLog>(*entity)};
}

CommandResult say_command(World& world, const CommandArgs& args) {
    const auto text = text_of(args, 0);
    if (!text) {
        return std::unexpected(text.error());
    }
    return request(world, args, "chat.say " + *text, parse_said(*text));
}

CommandResult world_command(World& world, const CommandArgs& args) {
    return to_channel(world, args, ChatChannel::World, "chat.world");
}

CommandResult local_command(World& world, const CommandArgs& args) {
    return to_channel(world, args, ChatChannel::Local, "chat.local");
}

CommandResult party_command(World& world, const CommandArgs& args) {
    return to_channel(world, args, ChatChannel::Party, "chat.party");
}

CommandResult whisper_command(World& world, const CommandArgs& args) {
    const auto name = args.parse<std::string>(0, "name");
    if (!name) {
        return std::unexpected(name.error());
    }
    const auto text = text_of(args, 1);
    if (!text) {
        return std::unexpected(text.error());
    }
    return request(world, args, std::format("chat.whisper {} {}", *name, *text),
                   Said{.channel = ChatChannel::Whisper, .name = *name, .text = *text});
}

void keep_logs(World& world) {
    if (!gameplay_api::is_authority(world)) {
        return;
    }
    ++world.resource<ChatRates>().clock;
    const std::vector<Listener> playing = listeners(world);
    for (const Entity entity : world.holders_of<ChatLog>()) {
        if (world.has<api::RetiredEntity>(entity) || world.has<api::RemoveNetEntity>(entity)) {
            continue;
        }
        const CharacterId character = world.get<ChatLog>(entity).character;
        const auto owner =
            std::ranges::find_if(playing, [&](const Listener& l) { return l.character.id == character; });
        if (owner == playing.end()) {
            world.add<api::RemoveNetEntity>(entity);
        } else {
            // Also without a new line: after a takeover the new connection gets the log.
            set_private(world, entity, owner->player);
        }
    }
}

void show_chat(World& world) {
    const auto log = own_log(world);
    auto& panels = world.resource<api::UiPanels>();
    if (panels.is_visible(panel) != log.has_value()) {
        check(panels.set_visible(panel, log.has_value()));
    }
    const ChatConfig config = world.resource<ChatConfig>();
    const api::UiGrids* grids = world.try_resource<api::UiGrids>();
    const bool windows_open = grids != nullptr && !grids->empty();
    std::vector<ChatLine> lines;
    if (!windows_open && log && *log) {
        lines = (*log)->lines;
    }
    const std::vector<ShownRow> rows = shown_rows(lines, config.row_chars(), config.shown_rows);
    // Row 1 is the lowest: it holds the newest line.
    auto& hud = world.resource<api::UiHud>();
    for (std::size_t n = 1; n <= config.shown_rows; ++n) {
        const std::string id = chat_row_widget(n);
        const bool visible = n <= rows.size();
        const api::HudState* state = hud.widget(id);
        if (state == nullptr) {
            throw api::FatalError("chat: no HUD widget " + id);
        }
        if (visible) {
            const ShownRow& row = rows[rows.size() - n];
            const api::HudStyle style{.color = channel_color(row.channel),
                                      .panel = api::SrgbColor(0.0F, 0.0F, 0.0F, 0.45F)};
            if (state->text != row.text) {
                check(hud.set_text(id, row.text));
            }
            if (!(hud.widget(id)->style == style)) {
                check(hud.set_style(id, style));
            }
        }
        if (hud.widget(id)->visible != visible) {
            check(hud.set_visible(id, visible));
        }
    }
}

CommandResult assert_line_command(World& world, const CommandArgs& args) {
    const auto expected = text_of(args, 0);
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto lines = lines_or_fail(world, args);
    if (!lines) {
        return std::unexpected(lines.error());
    }
    std::string shown;
    for (const ChatLine& line : *lines) {
        const std::string text = line_text(line);
        if (text == *expected) {
            return CommandOutcome::proceed();
        }
        shown += (shown.empty() ? "" : " | ") + text;
    }
    return std::unexpected(args.failure(std::format("no chat line `{}`; the log is [{}]", *expected, shown)));
}

CommandResult assert_no_line_command(World& world, const CommandArgs& args) {
    const auto unexpected_text = text_of(args, 0);
    if (!unexpected_text) {
        return std::unexpected(unexpected_text.error());
    }
    const auto lines = lines_or_fail(world, args);
    if (!lines) {
        return std::unexpected(lines.error());
    }
    for (const ChatLine& line : *lines) {
        if (const std::string text = line_text(line); text.find(*unexpected_text) != std::string::npos) {
            return std::unexpected(
                args.failure(std::format("the chat line `{}` contains `{}`", text, *unexpected_text)));
        }
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_chat::detail
