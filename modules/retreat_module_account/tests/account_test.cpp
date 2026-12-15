// The account module by itself: names, the dev login, records, routing between client and server, sessions across
// joins and takeovers, and the screens. Ports all tests of `crates/retreat_module_account/tests/account/main.rs`, in
// the same order (names_are_..., the_dev_login_..., the_screen_..., solo_login_..., signing_out_...,
// a_network_client_cannot_sign_out, records_keep_..., one_account_on_two_worlds_..., deleting_a_character_...,
// an_account_has_at_most_..., the_server_opens_a_session_..., a_takeover_moves_..., on_a_client_requests_...,
// log_in_and_create_with_an_empty_name_..., escape_opens_the_pause_menu_...). The rest (from
// NoClientMayActForSomeoneElse) are new in C++.
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "harness.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_module_account/records.hpp"

namespace retreat::modules_account {
namespace {

using gameplay_api::CharacterEntered;
using gameplay_api::CharacterId;
using gameplay_api::CharacterLeft;
using testing::Game;
using testing::PlayerId;

[[nodiscard]] bool contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}
[[nodiscard]] std::string problem(const std::string& name) {
    return name_problem(name, {.shortest = 3, .longest = 8}).value_or("");
}

// Ports `a_change_refused_by_a_conflict_is_decided_again_and_gives_up_with_a_reason` (a unit test of records.rs).
TEST(Account, AChangeRefusedByAConflictIsDecidedAgainAndGivesUpWithAReason) {
    std::size_t tries = 0;
    const auto done = decide_until_written<std::size_t>([&]() -> std::expected<std::size_t, AttemptFailure> {
        if (++tries < 3) {
            return std::unexpected(AttemptFailure{.conflict = true, .message = {}});
        }
        return tries;
    });
    EXPECT_EQ(done, (std::expected<std::size_t, std::string>(3U)));
    tries = 0;
    const auto gave_up = decide_until_written<int>([&]() -> std::expected<int, AttemptFailure> {
        ++tries;
        return std::unexpected(AttemptFailure{.conflict = true, .message = {}});
    });
    EXPECT_EQ(tries, conflict_attempts);
    ASSERT_FALSE(gave_up.has_value());
    EXPECT_NE(gave_up.error().find("try again"), std::string::npos) << gave_up.error();
    const auto refused = decide_until_written<int>([]() -> std::expected<int, AttemptFailure> {
        return std::unexpected(AttemptFailure{.conflict = false, .message = "taken"});
    });
    EXPECT_EQ(refused, (std::expected<int, std::string>(std::unexpect, "taken")));
}

TEST(Account, NamesAreLettersAndDigitsOfALengthStartingWithALetter) {
    EXPECT_EQ(problem("Alice"), "");
    EXPECT_EQ(problem("bob2"), "");
    EXPECT_TRUE(contains(problem("Al"), "has 2"));
    EXPECT_TRUE(contains(problem("Alexandria"), "has 10"));
    EXPECT_TRUE(contains(problem("Ann Lee"), "other characters"));
    EXPECT_TRUE(contains(problem("Zo\xC3\xAB"), "other characters"));
    EXPECT_TRUE(contains(problem("2pac"), "starts with a letter"));
    EXPECT_EQ(account_id_for_login("Alice").value, "alice");
}

TEST(Account, TheDevLoginLetsAValidNameInAsItsLowercaseAccount) {
    DevNameLogin check({.shortest = 3, .longest = 16});
    const auto decide = [&check](std::optional<std::string> token) {
        return check.check({.connection_id = 1, .token = std::move(token)});
    };
    const auto allowed = decide("Alice");
    EXPECT_EQ(allowed.verdict, engine_api::NetIdentityVerdict::Allow);
    EXPECT_EQ(allowed.player_id, "dev:alice");
    EXPECT_EQ(decide(std::nullopt).verdict, engine_api::NetIdentityVerdict::Deny);
    EXPECT_EQ(decide("a b").verdict, engine_api::NetIdentityVerdict::Deny);
    EXPECT_EQ(account_of_player_id("dev:alice").value_or(gameplay_api::AccountId{}).value, "alice");
    EXPECT_FALSE(account_of_player_id("guest-3").has_value());
    EXPECT_EQ(player_id_for_account({.value = "bob"}), "dev:bob");
}

TEST(Account, TheScreenFollowsTheSession) {
    EXPECT_EQ(account_screen(nullptr, false), AccountScreen::Login);
    EXPECT_EQ(account_screen(nullptr, true), AccountScreen::Joining);
    AccountSession session{.player = {.value = 0},
                           .account = {.value = "alice"},
                           .world = "dev",
                           .characters = {},
                           .playing = std::nullopt,
                           .notice = {}};
    EXPECT_EQ(account_screen(&session, true), AccountScreen::Characters);
    session.playing = CharacterId{.value = "alice-1"};
    EXPECT_EQ(account_screen(&session, true), AccountScreen::Playing);
}

TEST(Account, SoloLoginCreatePlayLogOutAndDelete) {
    Game game;
    game.ok("assert.account_screen login");
    game.ok("account.login Alice");
    EXPECT_EQ(game.app.world().resource<gameplay_api::SoloPlayer>().player, std::optional<PlayerId>(PlayerId{0}));
    game.ok("assert.account_screen characters");
    game.ok("account.create Bob");
    game.ok("account.create Ann");
    game.ok("assert.account_characters 0 Bob Ann");
    game.ok("assert.account_characters me Bob Ann");
    const auto listed = game.session(0).characters;
    ASSERT_EQ(listed.size(), 2U);
    EXPECT_EQ(listed[0].id.value, "alice-1");
    EXPECT_EQ(listed[1].id.value, "alice-2");
    // The picked character is the first; Next picks Ann.
    game.ok("account.pick_next");
    game.ok("account.play_picked");
    game.ok("assert.account_playing 0 Ann");
    game.ok("assert.account_screen playing");
    const auto entered = gameplay_api::read_messages<CharacterEntered>(game.app.world());
    ASSERT_EQ(entered.size(), 1U);
    EXPECT_EQ(entered[0].player, PlayerId{0});
    EXPECT_EQ(entered[0].character.name, "Ann");
    EXPECT_EQ(entered[0].character.account.value, "alice");
    EXPECT_TRUE(contains(game.error_of("account.play alice-1"), "already playing alice-2"));
    EXPECT_TRUE(contains(game.error_of("account.delete alice-2"), "while it is played"));
    game.ok("account.logout");
    game.ok("assert.account_playing 0 nobody");
    const auto left = gameplay_api::read_messages<CharacterLeft>(game.app.world());
    ASSERT_EQ(left.size(), 1U);
    EXPECT_EQ(left[0].character.value, "alice-2");
    // Delete asks first: one press arms, the second deletes the picked (Ann, still picked).
    game.ok("account.delete_picked");
    game.ok("assert.account_characters 0 Bob Ann");
    game.ok("account.delete_picked");
    game.ok("assert.account_characters 0 Bob");
}

TEST(Account, SigningOutReturnsToTheLoginSoAnotherAccountLogsIn) {
    Game game;
    game.ok("account.login Alice");
    game.ok("account.create Bob");
    game.ok("account.play_picked");
    EXPECT_TRUE(contains(game.error_of("account.sign_out"), "log out of the character first"));
    game.ok("account.logout");
    game.ok("account.sign_out");
    game.tick();
    EXPECT_FALSE(game.app.world().resource<gameplay_api::SoloPlayer>().player.has_value());
    game.ok("assert.account_screen login");
    game.ok("account.login Carol");
    game.ok("account.create Dan");
    game.ok("assert.account_characters me Dan");
}

TEST(Account, SigningOutAndInAgainInTheSameTickWorks) {
    Game game;
    game.ok("account.login Alice");
    game.ok("account.sign_out");
    game.ok("account.login Carol");
    EXPECT_EQ(game.session(0).account.value, "carol");
}

TEST(Account, ANetworkClientCannotSignOut) {
    Game game;
    game.app.world().resource<engine_api::NetInputQueue>().accepting = true;
    EXPECT_TRUE(contains(game.error_of("account.sign_out"), "reload the game"));
}

TEST(Account, RecordsKeepTheAccountAndNamesAreUniquePerWorldIgnoringCase) {
    Game game;
    game.ok("account.login alice");
    game.ok("account.create Bob");
    EXPECT_TRUE(contains(game.error_of("account.create BOB"), "the name BOB is taken"));
    EXPECT_TRUE(contains(game.session(0).notice, "taken"));
    EXPECT_TRUE(contains(game.error_of("account.create B"), "has 1"));
    const auto account = game.saved("account/alice");
    EXPECT_EQ(account["next_number"], 1);
    EXPECT_EQ(account["characters"][0]["name"], "Bob");
    EXPECT_EQ(account["characters"][0]["world"], "dev");
    EXPECT_EQ(game.saved("world/dev")["names"]["bob"], "alice-1");
    EXPECT_FALSE(game.saved("character/alice-1").is_null());
}

TEST(Account, OneAccountOnTwoWorldsAtOnceKeepsEveryCharacterOfBoth) {
    auto backend = std::make_unique<engine_store::SharedMemoryRecordBackend>();
    auto second = backend->share();
    auto reader = backend->share();
    Game dev{engine_store::RecordStore(std::move(backend))};
    Game two{engine_store::RecordStore(std::move(second))};
    two.ok("account.world two");
    dev.ok("account.login Alice");
    two.ok("account.login Alice");
    dev.ok("account.create Bob");
    two.ok("account.create Cid");
    dev.ok("account.create Ann");
    dev.ok("assert.account_characters me Bob Ann");
    two.ok("assert.account_characters me Cid");
    // Each world wrote the account record the other had changed: nothing is lost, numbers are never reused, and a
    // name is unique per world only.
    two.ok("account.create Bob");
    const engine_store::RecordStore store(std::move(reader));
    const auto account = store.read({.owner = "account/alice", .part = "account"});
    ASSERT_TRUE(account.has_value() && account->has_value());
    const auto record = account.value_or(std::nullopt).value_or(engine_store::StoredRecord{});
    std::vector<std::tuple<std::string, std::string, std::string>> listed;
    for (const auto& c : record.data["characters"]) {
        listed.emplace_back(c["id"].get<std::string>(), c["name"].get<std::string>(), c["world"].get<std::string>());
    }
    const std::vector<std::tuple<std::string, std::string, std::string>> expected = {
        {"alice-1", "Bob", "dev"}, {"alice-2", "Cid", "two"}, {"alice-3", "Ann", "dev"}, {"alice-4", "Bob", "two"}};
    EXPECT_EQ(listed, expected);
    // The world is chosen before anyone logs in, only where records are.
    EXPECT_TRUE(contains(dev.error_of("account.world three"), "before anyone logs in"));
    Game other;
    EXPECT_TRUE(contains(other.error_of("account.world Two"), "lowercase"));
}

TEST(Account, DeletingACharacterRemovesEveryModulePartAndFreesItsName) {
    Game game;
    game.ok("account.login alice");
    game.ok("account.create Bob");
    // Another module's record of the character (the spawn module's saved place).
    auto& store = game.app.world().resource<engine_store::RecordStore>();
    ASSERT_TRUE(store
                    .put({.owner = "character/alice-1", .part = "player_spawn"}, 1,
                         engine_store::Json{{"feet", {1, 0, 1}}, {"yaw", 0}})
                    .has_value());
    game.ok("account.delete alice-1");
    const auto parts = store.parts("character/alice-1");
    ASSERT_TRUE(parts.has_value());
    EXPECT_TRUE(parts->empty());
    game.ok("account.create Bob");
    game.ok("assert.account_characters 0 Bob");
    EXPECT_EQ(game.session(0).characters.at(0).id.value, "alice-2") << "numbers are never reused";
}

TEST(Account, AnAccountHasAtMostMaxCharactersInAWorld) {
    Game game(engine_store::RecordStore::in_memory(),
              AccountConfig{.world = "dev", .max_characters = 2, .name_length = {}});
    game.ok("account.login alice");
    game.ok("account.create Bob");
    game.ok("account.create Ann");
    EXPECT_TRUE(contains(game.error_of("account.create Cid"), "at most 2 characters"));
}

TEST(Account, TheServerOpensASessionForAJoinedLoginAndDecidesForItsSender) {
    Game game;
    game.join(3, "dev:alice");
    EXPECT_EQ(game.session(3).account.value, "alice");
    EXPECT_EQ(game.as_client(3, "account.create Bob"), "");
    // A refusal is no error for a network input: the player reads it as the notice.
    EXPECT_EQ(game.as_client(3, "account.create Bob"), "");
    EXPECT_TRUE(contains(game.session(3).notice, "taken"));
    EXPECT_EQ(game.as_client(3, "account.play alice-1"), "");
    EXPECT_EQ(game.session(3).playing.value_or(CharacterId{}).value, "alice-1");
    // The client leaves: its session ends.
    game.app.world().resource<engine_api::TickMessages<engine_api::NetClientLeft>>().write({.client_id = 3});
    game.tick();
    EXPECT_TRUE(game.sessions().empty());
}

TEST(Account, ATakeoverMovesTheSessionStillPlayingToTheNewConnection) {
    Game game;
    game.join(3, "dev:alice");
    EXPECT_EQ(game.as_client(3, "account.create Bob"), "");
    EXPECT_EQ(game.as_client(3, "account.play alice-1"), "");
    // The engine closed connection 3 because client 5 logged in as alice.
    engine_api::World& world = game.app.world();
    world.resource<engine_api::NetPlayerIds>().by_client.erase(3);
    world.resource<engine_api::TickMessages<engine_api::NetClientLeft>>().write({.client_id = 3});
    world.resource<engine_api::TickMessages<engine_api::NetClientRejoined>>().write(
        {.client_id = 5, .previous_client_id = 3});
    game.join(5, "dev:alice");
    ASSERT_EQ(game.sessions().size(), 1U);
    EXPECT_EQ(game.session(5).playing.value_or(CharacterId{}).value, "alice-1");
}

TEST(Account, OnAClientRequestsGoToTheServerAndPredictionsDoNothing) {
    Game game;
    engine_api::World& world = game.app.world();
    world.resource<engine_api::NetInputQueue>().accepting = true;
    // Logging in on a client sets the hello's token.
    game.ok("account.login Alice");
    EXPECT_EQ(world.resource<engine_api::NetClientIdentity>().token.value_or(""), "Alice");
    game.ok("assert.account_screen joining");
    EXPECT_TRUE(contains(game.error_of("account.login Other"), "already sent its login"));
    game.ok("account.create Bob");
    EXPECT_EQ(world.resource<engine_api::NetInputQueue>().lines, std::vector<std::string>{"account.create Bob"});
    // The client's own prediction of that line (sent by itself) changes nothing.
    EXPECT_EQ(game.as_client(7, "account.create Bob"), "");
    EXPECT_EQ(world.resource<engine_api::NetInputQueue>().lines.size(), 1U);
    EXPECT_TRUE(game.saved("character/alice-1").is_null());
}

// The notice line at the bottom of the login and character screens.
[[nodiscard]] std::string notice(Game& game) {
    game.app.run_schedule(engine_api::Schedule::Update);
    const engine_api::HudState* line = game.app.world().resource<engine_api::UiHud>().widget("account_notice");
    if (line == nullptr) {
        ADD_FAILURE() << "no notice widget";
        return {};
    }
    return line->visible ? line->text : std::string{};
}

// The line a field runs when it is submitted empty (Enter, or its button).
[[nodiscard]] std::string empty_submit_line(Game& game, const std::string& panel, const std::string& field) {
    const auto found = game.app.world().resource<engine_api::UiPanels>().text_field(panel, field);
    EXPECT_TRUE(found.has_value() && found->empty_submit_line.has_value())
        << panel << "/" << field << " says nothing when submitted empty";
    return found ? found->empty_submit_line.value_or("") : std::string{};
}

TEST(Account, LogInAndCreateWithAnEmptyNameSayToTypeOne) {
    Game game;
    EXPECT_EQ(notice(game), "");
    game.ok(empty_submit_line(game, "account_login", "name"));
    EXPECT_EQ(notice(game), "Type a name first, then press Log in");
    game.ok("account.login alice");
    EXPECT_EQ(notice(game), "") << "logging in clears the hint";
    game.ok(empty_submit_line(game, "account_characters", "new_name"));
    EXPECT_EQ(notice(game), "Type a name for the new character first, then press Create character");
    game.ok("account.create Hero");
    EXPECT_EQ(notice(game), "") << "a create replaces the hint";
    EXPECT_TRUE(contains(game.error_of("account.show_notice"), "give the text"));
}

TEST(Account, EscapeOpensThePauseMenuWithLogOutOnlyWhilePlaying) {
    Game game;
    const auto shown = [&game] {
        game.app.run_schedule(engine_api::Schedule::Update);
        return game.app.world().resource<engine_api::UiPanels>().is_visible("account_playing");
    };
    game.ok("account.login Alice");
    game.ok("account.create Bob");
    // Not playing: the command does nothing.
    game.ok("account.toggle_pause_menu");
    EXPECT_FALSE(shown());
    game.ok("account.play_picked");
    EXPECT_FALSE(shown()) << "playing shows no Log out button until Escape";
    game.ok("account.toggle_pause_menu");
    EXPECT_TRUE(shown());
    game.ok("account.toggle_pause_menu");
    EXPECT_FALSE(shown());
    // An open menu closes when the character logs out.
    game.ok("account.toggle_pause_menu");
    game.ok("account.logout");
    EXPECT_FALSE(shown());
}

// ---- new in C++ ----

TEST(Account, NoClientMayActForSomeoneElse) {
    Game game;
    game.join(3, "dev:alice");
    game.join(4, "dev:mallory");
    EXPECT_EQ(game.as_client(3, "account.create Bob"), "");
    // Another account's character can be neither played nor deleted.
    EXPECT_EQ(game.as_client(4, "account.play alice-1"), "");
    EXPECT_EQ(game.as_client(4, "account.delete alice-1"), "");
    EXPECT_FALSE(game.session(4).playing.has_value());
    EXPECT_FALSE(game.session(4).notice.empty());
    EXPECT_EQ(game.session(3).characters.size(), 1U);
    EXPECT_FALSE(game.saved("character/alice-1").is_null());
    // A connection without a session does nothing.
    EXPECT_TRUE(contains(game.as_client(9, "account.create Eve"), "is not logged in"));
    EXPECT_EQ(game.saved("world/dev")["names"].size(), 1U);
    // A client may send only these four; login, sign out and the world are not theirs.
    const auto& allowed = game.app.world().resource<engine_api::NetAllowedCommands>().ids;
    const std::set<std::string, std::less<>> expected = {"account.create", "account.delete", "account.logout",
                                                         "account.play"};
    EXPECT_EQ(allowed, expected);
}

TEST(Account, AnOverlongNameDoesNotGrowTheSessionPastOneNetworkValue) {
    Game game;
    game.join(3, "dev:alice");
    EXPECT_EQ(game.as_client(3, "account.create " + std::string(600, 'a')), "");
    EXPECT_FALSE(game.session(3).notice.empty());
    EXPECT_LT(game.session(3).notice.size(), 200U);
}

}  // namespace
}  // namespace retreat::modules_account
