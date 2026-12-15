// `party.*` requests (the crawler's routing rule) and the assertions.
#include <algorithm>
#include <expected>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/time.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/time.hpp"

namespace retreat::modules_party::detail {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandOutcome;
using api::CommandResult;
using api::World;
using gameplay_api::CharacterId;
using gameplay_api::PlayingCharacter;

namespace {

// A notice may repeat the name the client typed, and the view must stay within one network value: cut long ones.
[[nodiscard]] std::string fitted_notice(std::string why) {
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

// The character the command acts for, or the answer to give when there is none.
[[nodiscard]] std::expected<PlayingCharacter, CommandResult> requester(World& world, const CommandArgs& args) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(CommandResult(std::unexpected(player.error())));
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::unexpected(gameplay_api::refused(world, args, "you are not playing a character"));
    }
    return playing->character;
}

// Shows `result`'s refusal to `character` (its view's notice), or clears the notice. Before the view exists (the
// first tick) the notice has nowhere to go.
[[nodiscard]] CommandResult answer(World& world, const CharacterId& character,
                                   const std::expected<void, std::string>& result) {
    const auto entity = gameplay_api::named_entity(world, party_view_name(character));
    if (entity && world.has<PartyView>(*entity)) {
        auto& view = world.get<PartyView>(*entity);
        const std::string text = result ? std::string{} : fitted_notice(result.error());
        if (!text.empty()) {
            ++view.notice_serial;
        }
        view.notice = text;
    }
    return CommandOutcome::proceed();
}

// Runs a request that only needs the requester's own character.
template <class Request>
[[nodiscard]] CommandResult own_request(World& world, const CommandArgs& args, const char* line, Request request) {
    if (auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (!gameplay_api::route_request(world, line)) {
        return CommandOutcome::proceed();
    }
    const auto playing = requester(world, args);
    if (!playing) {
        return playing.error();
    }
    const std::expected<void, std::string> result = request(world.resource<PartyBook>(), playing->id);
    return answer(world, playing->id, result);
}

[[nodiscard]] std::string lowercase(std::string text) {
    for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return text;
}

[[nodiscard]] std::string joined(const std::vector<std::string>& words, const char* between) {
    std::string out;
    for (const std::string& word : words) {
        if (!out.empty()) {
            out += between;
        }
        out += word;
    }
    return out;
}

[[nodiscard]] std::expected<PartyView, api::CommandError> view_or_fail(World& world, const CommandArgs& args) {
    auto view = own_view(world);
    if (!view) {
        return std::unexpected(args.failure("this machine's player has no party view (not playing, or not yet sent)"));
    }
    return *std::move(view);
}

}  // namespace

std::optional<PartyView> own_view(World& world) {
    const auto player = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                      world.resource<gameplay_api::SoloPlayer>());
    if (!player) {
        return std::nullopt;
    }
    const auto playing = gameplay_api::playing_body(world, *player);
    if (!playing) {
        return std::nullopt;
    }
    const auto entity = gameplay_api::named_entity(world, party_view_name(playing->character.id));
    if (!entity || !world.has<PartyView>(*entity)) {
        return std::nullopt;
    }
    return world.get<PartyView>(*entity);
}

CommandResult invite_command(World& world, const CommandArgs& args) {
    if (auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const std::string name(args.rest(0)[0]);
    if (!gameplay_api::route_request(world, "party.invite " + name)) {
        return CommandOutcome::proceed();
    }
    const auto inviter = requester(world, args);
    if (!inviter) {
        return inviter.error();
    }
    std::expected<void, std::string> result;
    if (const auto invitee = gameplay_api::playing_character_named(world, name); !invitee) {
        result = std::unexpected(std::format("nobody called {} is playing", name));
    } else {
        const PartyConfig config = world.resource<PartyConfig>();
        const auto timestep = world.resource<const api::FixedTime>().timestep_ns();
        const auto ticks = std::max(gameplay_api::ticks_from_seconds(config.invite_seconds, timestep), 1U);
        result = world.resource<PartyBook>().invite(inviter->id, invitee->character.id, config.max_members, ticks);
    }
    return answer(world, inviter->id, result);
}

CommandResult accept_command(World& world, const CommandArgs& args) {
    const std::size_t max = world.resource<PartyConfig>().max_members;
    return own_request(world, args, "party.accept",
                       [max](PartyBook& book, const CharacterId& id) -> std::expected<void, std::string> {
                           const auto party = book.accept(id, max);
                           if (!party) {
                               return std::unexpected(party.error());
                           }
                           return {};
                       });
}

CommandResult decline_command(World& world, const CommandArgs& args) {
    return own_request(world, args, "party.decline",
                       [](PartyBook& book, const CharacterId& id) { return book.decline(id); });
}

CommandResult leave_command(World& world, const CommandArgs& args) {
    return own_request(world, args, "party.leave",
                       [](PartyBook& book, const CharacterId& id) { return book.leave(id); });
}

CommandResult kick_command(World& world, const CommandArgs& args) {
    if (auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const std::string name(args.rest(0)[0]);
    if (!gameplay_api::route_request(world, "party.kick " + name)) {
        return CommandOutcome::proceed();
    }
    const auto leader = requester(world, args);
    if (!leader) {
        return leader.error();
    }
    std::expected<void, std::string> result;
    if (const auto member = gameplay_api::playing_character_named(world, name); !member) {
        result = std::unexpected(std::format("nobody called {} is playing", name));
    } else {
        result = world.resource<PartyBook>().kick(leader->id, member->character.id);
    }
    return answer(world, leader->id, result);
}

CommandResult toggle_command(World& world, const CommandArgs& args) {
    if (auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    PanelWanted& panel_wanted = world.resource<PanelWanted>();
    panel_wanted.wanted = !panel_wanted.wanted;
    return CommandOutcome::proceed();
}

CommandResult assert_members_command(World& world, const CommandArgs& args) {
    const auto words = args.rest(0);
    if (words.empty()) {
        return std::unexpected(args.failure("expected the member names, or `nobody`"));
    }
    const auto view = view_or_fail(world, args);
    if (!view) {
        return std::unexpected(view.error());
    }
    std::vector<std::string> expected;
    if (!(words.size() == 1 && words[0] == "nobody")) {
        for (const auto& word : words) {
            expected.push_back(lowercase(std::string(word)));
        }
    }
    std::vector<std::string> actual;
    for (const std::string& name : view->members) {
        actual.push_back(lowercase(name));
    }
    if (actual == expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(
        std::format("the party is [{}], expected [{}]", joined(view->members, ", "), joined(expected, ", "))));
}

CommandResult assert_invited_command(World& world, const CommandArgs& args) {
    if (auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto view = view_or_fail(world, args);
    if (!view) {
        return std::unexpected(view.error());
    }
    std::string expected(args.rest(0)[0]);
    if (expected == "nobody") {
        expected.clear();
    }
    if (lowercase(view->invited_by) == lowercase(expected)) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("invited by `{}`, expected `{}`", view->invited_by, expected)));
}

CommandResult assert_notice_command(World& world, const CommandArgs& args) {
    std::vector<std::string> words;
    for (const auto& word : args.rest(0)) {
        words.emplace_back(word);
    }
    const std::string expected = joined(words, " ");
    const auto view = view_or_fail(world, args);
    if (!view) {
        return std::unexpected(view.error());
    }
    if (view->notice == expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("the party notice is `{}`, expected `{}`", view->notice, expected)));
}

}  // namespace retreat::modules_party::detail
