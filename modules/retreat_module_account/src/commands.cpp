// `account.*` commands that change an account (routed by the contract's `route`), and the assertions.
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/acting.hpp"
#include "retreat_gameplay_api/expedition.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_account/records.hpp"

namespace retreat::modules_account::detail {

namespace {

namespace api = engine_api;
using api::CommandArgs;
using api::CommandOutcome;
using api::CommandResult;
using api::Entity;
using api::World;
using gameplay_api::CharacterId;
using gameplay_api::PlayerId;

[[nodiscard]] bool is_live(World& world, Entity entity) {
    return !world.has<api::RetiredEntity>(entity) && !world.has<api::RemoveNetEntity>(entity);
}

// Shows `why` to `player` (as its session's notice). A refusal is no error for a network input; a script line fails
// with it.
// A notice may repeat what the client typed, and the session must stay within one network value: cut long ones.
std::string fitted_notice(std::string why) {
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

CommandResult refuse(World& world, const CommandArgs& args, PlayerId player, const std::string& why) {
    if (const auto session = session_of(world, player)) {
        world.get<AccountSession>(*session).notice = fitted_notice(why);
    }
    if (world.resource<api::NetCommandSender>().client_id.has_value()) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(why));
}

// The session entity of the player a deciding command acts for.
struct Deciding {
    PlayerId player;
    Entity session{};
};

std::expected<Deciding, api::CommandError> deciding_session(World& world, const CommandArgs& args) {
    const auto player = gameplay_api::actor(world, args);
    if (!player) {
        return std::unexpected(player.error());
    }
    const auto session = session_of(world, *player);
    if (!session) {
        return std::unexpected(
            args.failure(std::format("player {} is not logged in; log in with `account.login <name>`", player->value)));
    }
    return Deciding{.player = *player, .session = *session};
}

void clear_notice(World& world, Entity entity) {
    auto& session = world.get<AccountSession>(entity);
    if (!session.notice.empty()) {
        session.notice.clear();
    }
}

// `[a, b]` with each item quoted, as the Rust build printed a list of names with `{:?}`.
std::string quoted_list(const std::vector<std::string>& items) {
    std::string text = "[";
    for (std::size_t index = 0; index < items.size(); ++index) {
        text += (index == 0 ? "\"" : ", \"") + items[index] + "\"";
    }
    return text + "]";
}

[[nodiscard]] bool equal_ignoring_case(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t index = 0; index < a.size(); ++index) {
        const auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[index]) != lower(b[index])) {
            return false;
        }
    }
    return true;
}

// The session of the player named by argument 0 (`me`: this machine's player), on any machine (sessions are shared
// state).
std::expected<AccountSession, api::CommandError> session_for_assert(World& world, const CommandArgs& args) {
    const auto named = args.parse<std::string>(0, "player");
    if (!named) {
        return std::unexpected(named.error());
    }
    PlayerId player;
    if (*named == "me") {
        const auto local = gameplay_api::local_player_id(world.resource<api::NetLocalClient>(),
                                                         world.resource<gameplay_api::SoloPlayer>());
        if (!local) {
            return std::unexpected(args.failure("this machine has no player yet (not joined or logged in)"));
        }
        player = *local;
    } else {
        const auto parsed = args.parse<std::uint32_t>(0, "player");
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        player = PlayerId{.value = *parsed};
    }
    const auto entity = session_of(world, player);
    if (!entity) {
        return std::unexpected(args.failure(std::format("player {} has no session", player.value)));
    }
    return session_copy(world, *entity);
}

}  // namespace

void send_to_server(World& world, std::string line) {
    world.resource<api::NetInputQueue>().push(std::move(line));
}

CommandResult world_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "world");
    if (!name) {
        return std::unexpected(name.error());
    }
    if (!world.has_resource<engine_store::RecordStore>()) {
        return std::unexpected(
            args.failure("only the server chooses its world (this machine has no records: a network client)"));
    }
    std::size_t open = 0;
    for (const Entity entity : world.holders_of<AccountSession>()) {
        if (is_live(world, entity)) {
            open += 1;
        }
    }
    if (open > 0) {
        return std::unexpected(
            args.failure(std::format("{} players are logged in; choose the world before anyone logs in", open)));
    }
    AccountConfig config = world.resource<AccountConfig>();
    config.world = *name;
    if (const auto valid = config.validate(); !valid) {
        return std::unexpected(args.failure(valid.error()));
    }
    world.insert_resource(gameplay_api::GameWorld{.id = config.world});
    world.insert_resource(std::move(config));
    return CommandOutcome::proceed();
}

CommandResult login_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "name");
    if (!name) {
        return std::unexpected(name.error());
    }
    const NameLength length = world.resource<AccountConfig>().name_length;
    if (const auto problem = name_problem(*name, length)) {
        world.resource<AccountPicker>().local_notice = *problem;
        return std::unexpected(args.failure(*problem));
    }
    if (world.resource<api::NetInputQueue>().accepting) {
        auto& identity = world.resource<api::NetClientIdentity>();
        if (identity.token.has_value()) {
            return std::unexpected(
                args.failure("this client already sent its login; reload the game to log in as someone else"));
        }
        identity.token = *name;
        auto& picker = world.resource<AccountPicker>();
        picker.login_sent = *name;
        picker.local_notice.clear();
        return CommandOutcome::proceed();
    }
    if (const auto opened = open_session(world, solo_player, account_id_for_login(*name)); !opened) {
        return std::unexpected(args.failure(opened.error()));
    }
    world.resource<gameplay_api::SoloPlayer>().player = solo_player;
    world.resource<AccountPicker>().local_notice.clear();
    return CommandOutcome::proceed();
}

CommandResult sign_out_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    if (world.resource<api::NetInputQueue>().accepting) {
        const std::string problem = "reload the game to log in as someone else";
        world.resource<AccountPicker>().local_notice = problem;
        return std::unexpected(args.failure(problem));
    }
    const auto entity = session_of(world, solo_player);
    if (!entity) {
        return std::unexpected(args.failure("nobody is logged in"));
    }
    if (session_copy(world, *entity).playing.has_value()) {
        return std::unexpected(args.failure("log out of the character first"));
    }
    world.add<api::RemoveNetEntity>(*entity);
    world.resource<gameplay_api::SoloPlayer>().player = std::nullopt;
    auto& picker = world.resource<AccountPicker>();
    picker.picked = 0;
    picker.delete_armed = std::nullopt;
    picker.local_notice.clear();
    return CommandOutcome::proceed();
}

CommandResult create_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "character name");
    if (!name) {
        return std::unexpected(name.error());
    }
    // A new attempt replaces this machine's hint ("type a name first").
    world.resource<AccountPicker>().local_notice.clear();
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            send_to_server(world, "account.create " + *name);
            return CommandOutcome::proceed();
        case gameplay_api::Route::Ignore:
            return CommandOutcome::proceed();
        case gameplay_api::Route::Decide:
            break;
    }
    const auto deciding = deciding_session(world, args);
    if (!deciding) {
        return std::unexpected(deciding.error());
    }
    const gameplay_api::AccountId account = session_copy(world, deciding->session).account;
    const AccountConfig config = world.resource<AccountConfig>();
    auto* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return std::unexpected(args.failure("this app has no server records"));
    }
    auto made = create_character(*store, config, account, *name);
    if (!made) {
        return refuse(world, args, deciding->player, made.error());
    }
    auto& session = world.get<AccountSession>(deciding->session);
    session.characters.push_back(*std::move(made));
    session.notice.clear();
    return CommandOutcome::proceed();
}

std::expected<void, std::string> play_character(World& world, PlayerId player, Entity entity,
                                                const CharacterId& character) {
    const AccountSession current = session_copy(world, entity);
    if (current.playing.has_value()) {
        return std::unexpected(std::format("already playing {}; log out first", current.playing->value));
    }
    const CharacterSummary* listed = current.character(character);
    if (listed == nullptr) {
        return std::unexpected(
            std::format("character {} is not one of this account's characters in this world", character.value));
    }
    const CharacterSummary chosen = *listed;
    auto& session = world.get<AccountSession>(entity);
    session.playing = chosen.id;
    session.notice.clear();
    gameplay_api::write_message(
        world, gameplay_api::CharacterEntered{.player = player,
                                              .character = gameplay_api::PlayingCharacter{
                                                  .id = chosen.id, .name = chosen.name, .account = current.account}});
    return {};
}

std::expected<void, std::string> delete_listed_character(World& world, Entity entity, const CharacterId& character) {
    const AccountSession current = session_copy(world, entity);
    if (current.playing == std::optional<CharacterId>(character)) {
        return std::unexpected("a character cannot be deleted while it is played; log out first");
    }
    const AccountConfig config = world.resource<AccountConfig>();
    auto* store = world.try_resource<engine_store::RecordStore>();
    if (store == nullptr) {
        return std::unexpected("this app has no server records");
    }
    if (const auto deleted = delete_character(*store, config, current.account, character); !deleted) {
        return std::unexpected(deleted.error());
    }
    auto& session = world.get<AccountSession>(entity);
    std::erase_if(session.characters, [&](const CharacterSummary& listed) { return listed.id == character; });
    session.notice.clear();
    return {};
}

CommandResult play_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::string>(0, "character id");
    if (!id) {
        return std::unexpected(id.error());
    }
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            send_to_server(world, "account.play " + *id);
            return CommandOutcome::proceed();
        case gameplay_api::Route::Ignore:
            return CommandOutcome::proceed();
        case gameplay_api::Route::Decide:
            break;
    }
    const auto deciding = deciding_session(world, args);
    if (!deciding) {
        return std::unexpected(deciding.error());
    }
    if (const auto played = play_character(world, deciding->player, deciding->session, CharacterId{.value = *id});
        !played) {
        return refuse(world, args, deciding->player, played.error());
    }
    return CommandOutcome::proceed();
}

CommandResult logout_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(0); !count) {
        return std::unexpected(count.error());
    }
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            send_to_server(world, "account.logout");
            return CommandOutcome::proceed();
        case gameplay_api::Route::Ignore:
            return CommandOutcome::proceed();
        case gameplay_api::Route::Decide:
            break;
    }
    const auto deciding = deciding_session(world, args);
    if (!deciding) {
        return std::unexpected(deciding.error());
    }
    const auto character = session_copy(world, deciding->session).playing;
    if (!character) {
        return refuse(world, args, deciding->player, "no character is being played");
    }
    world.get<AccountSession>(deciding->session).playing = std::nullopt;
    clear_notice(world, deciding->session);
    gameplay_api::write_message(world,
                                gameplay_api::CharacterLeft{.player = deciding->player, .character = *character});
    return CommandOutcome::proceed();
}

CommandResult delete_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(1); !count) {
        return std::unexpected(count.error());
    }
    const auto id = args.parse<std::string>(0, "character id");
    if (!id) {
        return std::unexpected(id.error());
    }
    switch (gameplay_api::route(world)) {
        case gameplay_api::Route::SendToServer:
            send_to_server(world, "account.delete " + *id);
            return CommandOutcome::proceed();
        case gameplay_api::Route::Ignore:
            return CommandOutcome::proceed();
        case gameplay_api::Route::Decide:
            break;
    }
    const auto deciding = deciding_session(world, args);
    if (!deciding) {
        return std::unexpected(deciding.error());
    }
    if (const auto deleted = delete_listed_character(world, deciding->session, CharacterId{.value = *id}); !deleted) {
        return refuse(world, args, deciding->player, deleted.error());
    }
    return CommandOutcome::proceed();
}

CommandResult assert_characters_command(World& world, const CommandArgs& args) {
    if (args.rest(0).empty()) {
        return std::unexpected(args.failure("expected a player, then the character names (none: no characters)"));
    }
    const auto session = session_for_assert(world, args);
    if (!session) {
        return std::unexpected(session.error());
    }
    std::vector<std::string> actual;
    for (const CharacterSummary& character : session->characters) {
        actual.push_back(character.name);
    }
    const auto rest = args.rest(1);
    const std::vector<std::string> expected(rest.begin(), rest.end());
    if (actual == expected) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(std::format("player {} lists characters {}, expected {}", session->player.value,
                                                    quoted_list(actual), quoted_list(expected))));
}

CommandResult assert_playing_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto expected = args.parse<std::string>(1, "character name");
    if (!expected) {
        return std::unexpected(expected.error());
    }
    const auto session = session_for_assert(world, args);
    if (!session) {
        return std::unexpected(session.error());
    }
    std::string actual = "nobody";
    if (session->playing) {
        if (const CharacterSummary* listed = session->character(*session->playing)) {
            actual = listed->name;
        }
    }
    if (equal_ignoring_case(actual, *expected)) {
        return CommandOutcome::proceed();
    }
    return std::unexpected(
        args.failure(std::format("player {} is playing {}, expected {}", session->player.value, actual, *expected)));
}

CommandResult assert_played_command(World& world, const CommandArgs& args) {
    if (const auto count = args.expect_count(2); !count) {
        return std::unexpected(count.error());
    }
    const auto name = args.parse<std::string>(0, "character name");
    const auto answer = args.parse<std::string>(1, "yes or no");
    if (!name) {
        return std::unexpected(name.error());
    }
    if (!answer) {
        return std::unexpected(answer.error());
    }
    if (*answer != "yes" && *answer != "no") {
        return std::unexpected(args.failure("give yes or no"));
    }
    const bool expected = *answer == "yes";
    bool played = false;
    for (const Entity entity : world.holders_of<AccountSession>()) {
        if (!is_live(world, entity)) {
            continue;
        }
        const auto& session = world.get<const AccountSession>(entity);
        if (!session.playing) {
            continue;
        }
        const CharacterSummary* listed = session.character(*session.playing);
        if (listed != nullptr && equal_ignoring_case(listed->name, *name)) {
            played = true;
        }
    }
    if (played != expected) {
        return std::unexpected(args.failure(std::format("{} is {}played", *name, played ? "" : "not ")));
    }
    return CommandOutcome::proceed();
}

}  // namespace retreat::modules_account::detail
