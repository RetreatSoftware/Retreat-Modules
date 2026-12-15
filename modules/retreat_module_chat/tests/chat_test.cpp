// The chat's pure rules and the module on a server. Ports all tests of `crates/retreat_module_chat/tests/chat/main.rs`,
// in the same order (a_typed_line_..., local_speech_..., the_rate_limit_..., lines_wrap_..., whispers_read_...,
// each_channel_..., a_whisper_reaches_..., too_many_lines_..., a_log_keeps_..., a_line_longer_...,
// a_line_from_someone_else_..., the_first_line_..., lines_are_silent_by_default, a_too_loud_line_...,
// after_a_logout_and_login_...); the last three tests are new in C++.
#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/simulation_rng.hpp"
#include "retreat_engine_api/sound.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_gameplay_api/local_player.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_module_chat/module.hpp"

namespace retreat::modules_chat {
namespace {

using gameplay_api::CharacterId;
using gameplay_api::PartyMember;
using gameplay_api::PlayerId;
using gameplay_api::Vec3;
using Lines = std::vector<std::string>;

// ---- Pure rules ----

[[nodiscard]] Said said(const std::string& line) {
    return parse_said(line).value_or(Said{.channel = ChatChannel::System, .name = {}, .text = "refused"});
}
[[nodiscard]] std::string why(const std::string& line) {
    const auto parsed = parse_said(line);
    return parsed ? std::string{} : parsed.error();
}
[[nodiscard]] Said to(ChatChannel channel, const std::string& text) {
    return Said{.channel = channel, .name = {}, .text = text};
}

TEST(ChatRules, ATypedLineNamesItsChannelWithASlashWord) {
    EXPECT_EQ(said("hello all"), to(ChatChannel::World, "hello all"));
    EXPECT_EQ(said("/p  ready?"), to(ChatChannel::Party, "ready?"));
    EXPECT_EQ(said("/l here"), to(ChatChannel::Local, "here"));
    EXPECT_EQ(said("/world hi"), to(ChatChannel::World, "hi"));
    EXPECT_EQ(said("/w Bob meet me"), (Said{.channel = ChatChannel::Whisper, .name = "Bob", .text = "meet me"}));
    EXPECT_EQ(why("/w Bob"), "whisper as /w <name> <text>");
    EXPECT_EQ(why("/p"), "say something");
    EXPECT_TRUE(why("/x hi").starts_with("unknown channel /x"));
}

TEST(ChatRules, LocalSpeechCarriesOnlyNearAndInTheSameArea) {
    const Vec3 here{0.0F, 0.0F, 0.0F};
    const std::optional<std::string> city = "city";
    EXPECT_TRUE(hears_local(city, here, city, Vec3{29.0F, 5.0F, 0.0F}, 30.0F));
    EXPECT_FALSE(hears_local(city, here, city, Vec3{31.0F, 0.0F, 0.0F}, 30.0F));
    EXPECT_FALSE(hears_local(city, here, "dungeon", here, 30.0F));
}

TEST(ChatRules, TheRateLimitCountsLinesInTheWindowOnly) {
    const std::vector<std::uint64_t> two = {1, 2};
    const std::vector<std::uint64_t> three = {1, 2, 3};
    EXPECT_TRUE(rate_allows(two, 10, 100, 3));
    EXPECT_FALSE(rate_allows(three, 10, 100, 3));
    EXPECT_TRUE(rate_allows(three, 102, 100, 3)) << "the first lines left the window";
}

[[nodiscard]] ChatLine chat_line(std::uint32_t serial, ChatChannel channel, const std::string& name,
                                 const std::string& text, bool outgoing = false) {
    return ChatLine{.serial = serial, .channel = channel, .name = name, .text = text, .outgoing = outgoing};
}

TEST(ChatRules, LinesWrapAtSpacesAndShowTheNewestRows) {
    EXPECT_EQ(wrap("one two three", 7), (Lines{"one two", "three"}));
    EXPECT_EQ(wrap("abcdefghij", 4), (Lines{"abcd", "efgh", "ij"}));
    EXPECT_EQ(wrap("\xC3\xA9\xC3\xA9\xC3\xA9", 2), (Lines{"\xC3\xA9\xC3\xA9", "\xC3\xA9"})) << "characters, not bytes";
    const std::vector<ChatLine> lines = {chat_line(1, ChatChannel::World, "Ada", "old"),
                                         chat_line(2, ChatChannel::World, "Ada", "one two three")};
    const auto rows = shown_rows(lines, 14, 2);
    ASSERT_EQ(rows.size(), 2U);
    EXPECT_EQ(rows[0].text, "[World] Ada:");
    EXPECT_EQ(rows[1].text, "one two three");
}

TEST(ChatRules, WhispersReadFromAndTo) {
    EXPECT_EQ(line_text(chat_line(1, ChatChannel::Whisper, "Ada", "hi")), "[From Ada] hi");
    EXPECT_EQ(line_text(chat_line(1, ChatChannel::Whisper, "Bob", "hi", true)), "[To Bob] hi");
}

// ---- The module on a server ----

class Game {
public:
    explicit Game(const ChatConfig& config = {}) {
        app.world().insert_resource(config);
        app.world().insert_resource(engine_api::SimulationRng::from_seed(1));
        engine_api::add_ui_grid_contract(app);
        install_chat(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value()) << (finished ? "" : finished.error().message);
    }

    // A playing body of `<name>-1` for `player_id` at `x` in `area`.
    engine_api::Entity player(std::uint32_t player_id, const std::string& name, float x, const std::string& area) {
        engine_api::World& world = app.world();
        std::string lower = name;
        lower[0] = static_cast<char>(lower[0] - 'A' + 'a');
        const engine_api::Entity body = world.spawn();
        EXPECT_TRUE(world.set_name(body, "character_" + lower + "-1_1").has_value());
        world.add<PlayerId>(body, PlayerId{.value = player_id});
        world.add<gameplay_api::PlayingCharacter>(
            body,
            gameplay_api::PlayingCharacter{.id = {.value = lower + "-1"}, .name = name, .account = {.value = lower}});
        world.add<engine_api::Transform>(body, engine_api::Transform{.translation = Vec3{x, 0.9F, 0.0F}});
        world.add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {.value = area}});
        return body;
    }

    void tick() {
        app.run_fixed_tick();
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }

    void send(std::uint32_t player_id, const std::string& line) {
        app.world().resource<engine_api::NetCommandSender>().client_id = player_id;
        const auto result = engine_api::run_command_line(app.world(), line);
        EXPECT_TRUE(result.has_value()) << line << ": " << (result ? "" : result.error().message);
        app.world().resource<engine_api::NetCommandSender>().client_id = std::nullopt;
        tick();
    }

    [[nodiscard]] std::optional<engine_api::Entity> log_entity(const std::string& name) {
        return gameplay_api::named_entity(app.world(), chat_log_name({.value = name + "-1"}));
    }

    // The lines of `<name>-1`'s log as they read.
    [[nodiscard]] Lines log(const std::string& name) {
        Lines lines;
        if (const auto entity = log_entity(name)) {
            for (const ChatLine& line : app.world().get<ChatLog>(*entity).lines) {
                lines.push_back(line_text(line));
            }
        }
        return lines;
    }

    [[nodiscard]] bool heard_text(const std::string& name, const std::string& part) {
        for (const std::string& line : log(name)) {
            if (line.find(part) != std::string::npos) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] std::uint32_t log_client(const std::string& name) {
        const auto entity = log_entity(name);
        if (!entity) {
            ADD_FAILURE() << "no log of " << name;
            return 0;
        }
        return app.world().get<engine_api::NetPrivateTo>(*entity).client_id;
    }

    // The sound ids asked for since the last call, with whether they are placed in the world.
    [[nodiscard]] std::vector<std::pair<std::string, bool>> heard() {
        std::vector<std::pair<std::string, bool>> found;
        auto& requests = app.world().resource<engine_api::SoundEvents>().requests;
        found.reserve(requests.size());
        for (const engine_api::SoundEvent& event : requests) {
            found.emplace_back(event.id, event.at.has_value());
        }
        requests.clear();
        return found;
    }

    engine_api::App app;
};

TEST(ChatModule, EachChannelReachesItsListenersOnly) {
    Game game;
    const auto ada = game.player(0, "Ada", 0.0F, "city");
    const auto bob = game.player(1, "Bob", 10.0F, "city");
    game.player(2, "Cid", 60.0F, "city");
    game.player(3, "Dee", 500.0F, "dungeon");
    game.app.world().add<PartyMember>(ada, PartyMember{.party = 1});
    game.app.world().add<PartyMember>(bob, PartyMember{.party = 1});
    game.tick();

    game.send(0, "chat.say hello world");
    for (const char* name : {"ada", "bob", "cid", "dee"}) {
        EXPECT_TRUE(game.heard_text(name, "[World] Ada: hello world")) << name;
    }
    game.send(0, "chat.say /l anyone near?");
    EXPECT_TRUE(game.heard_text("bob", "[Local] Ada: anyone near?"));
    EXPECT_FALSE(game.heard_text("cid", "anyone near")) << "60 m away";
    EXPECT_FALSE(game.heard_text("dee", "anyone near")) << "another area";
    game.send(3, "chat.party alone");
    ASSERT_FALSE(game.log("dee").empty());
    EXPECT_EQ(game.log("dee").back(), "[System] you are not in a party");
    game.send(1, "chat.say /p ready");
    EXPECT_TRUE(game.heard_text("ada", "[Party] Bob: ready"));
    EXPECT_TRUE(game.heard_text("bob", "[Party] Bob: ready"));
    EXPECT_FALSE(game.heard_text("cid", "ready"));
    // Every channel works in the dungeon too.
    game.send(3, "chat.world from below");
    EXPECT_TRUE(game.heard_text("ada", "[World] Dee: from below"));
}

TEST(ChatModule, AWhisperReachesOnlyTheTwoPlayersAndLogsArePrivate) {
    Game game;
    game.player(0, "Ada", 0.0F, "city");
    game.player(1, "Bob", 10.0F, "city");
    game.player(2, "Cid", 11.0F, "city");
    game.send(0, "chat.say /w bob secret plan");
    EXPECT_EQ(game.log("bob"), (Lines{"[From Ada] secret plan"}));
    EXPECT_EQ(game.log("ada"), (Lines{"[To Bob] secret plan"}));
    EXPECT_TRUE(game.log("cid").empty());
    EXPECT_EQ(game.log_client("ada"), 0U);
    EXPECT_EQ(game.log_client("bob"), 1U);
    game.send(0, "chat.whisper Nobody hi");
    EXPECT_EQ(game.log("ada").back(), "[System] nobody called Nobody is playing");
}

TEST(ChatModule, TooManyLinesTooFastAreRefusedUntilTheWindowPasses) {
    Game game(ChatConfig{.max_lines = 2, .window_seconds = 0.5F});
    game.player(0, "Ada", 0.0F, "city");
    game.send(0, "chat.world one");
    game.send(0, "chat.world two");
    game.send(0, "chat.world three");
    EXPECT_EQ(game.log("ada"),
              (Lines{"[World] Ada: one", "[World] Ada: two", "[System] you are sending too fast; wait a moment"}));
    for (int i = 0; i < 40; ++i) {
        game.tick();
    }
    game.send(0, "chat.world four");
    EXPECT_EQ(game.log("ada").back(), "[World] Ada: four");
}

TEST(ChatModule, ALogKeepsItsNewestLinesAndGoesWithItsCharacter) {
    Game game(ChatConfig{.max_lines = 10, .log_lines = 2});
    const auto ada = game.player(0, "Ada", 0.0F, "city");
    for (const char* word : {"a", "b", "c"}) {
        game.send(0, std::string("chat.world ") + word);
    }
    EXPECT_EQ(game.log("ada"), (Lines{"[World] Ada: b", "[World] Ada: c"}));
    game.app.world().despawn(ada);
    game.tick();
    EXPECT_FALSE(game.log_entity("ada").has_value()) << "the log leaves with its character";
}

TEST(ChatModule, ALineLongerThanTheLimitIsRefused) {
    Game game(ChatConfig{.max_chars = 5});
    game.player(0, "Ada", 0.0F, "city");
    game.send(0, "chat.world toolong");
    EXPECT_EQ(game.log("ada"), (Lines{"[System] a line holds at most 5 characters"}));
}

// ---- Sounds ----

using Heard = std::vector<std::pair<std::string, bool>>;

[[nodiscard]] ChatConfig with_sound() {
    return ChatConfig{.max_lines = 20, .line_sound = gameplay_api::SoundCue{.path = "sounds/chat.wav", .volume = 0.5F}};
}

// Ada (player 0) and Bob (player 1), who plays on this machine.
engine_api::Entity bob_listens(Game& game) {
    game.app.world().resource<gameplay_api::SoloPlayer>().player = PlayerId{.value = 1};
    game.player(0, "Ada", 0.0F, "city");
    const auto bob = game.player(1, "Bob", 1.0F, "city");
    game.tick();
    return bob;
}

TEST(ChatModule, ALineFromSomeoneElseOrTheSystemIsHeardOnceAndOwnLinesAreSilent) {
    Game game(with_sound());
    bob_listens(game);
    // Bob's first line makes his log: it is his own, so it is silent.
    game.send(1, "chat.world hello");
    EXPECT_TRUE(game.heard().empty()) << "own lines are silent";
    game.send(0, "chat.world hi Bob");
    EXPECT_EQ(game.heard(), (Heard{{"chat/bob-1/2", false}}));
    for (int i = 0; i < 10; ++i) {
        game.tick();
    }
    EXPECT_TRUE(game.heard().empty()) << "a line is heard once";
    game.send(1, "chat.whisper Ada psst");
    EXPECT_TRUE(game.heard().empty()) << "a whisper Bob sent is his own";
    game.send(0, "chat.whisper Bob psst");
    EXPECT_EQ(game.heard(), (Heard{{"chat/bob-1/4", false}}));
    game.send(1, "chat.party anyone?");
    EXPECT_EQ(game.heard(), (Heard{{"chat/bob-1/5", false}})) << "a [System] line sounds";
}

TEST(ChatModule, TheFirstLineOfANewLogIsHeard) {
    Game game(with_sound());
    bob_listens(game);
    game.send(0, "chat.world first");
    EXPECT_EQ(game.heard(), (Heard{{"chat/bob-1/1", false}}));
}

TEST(ChatModule, LinesAreSilentByDefault) {
    Game game;
    bob_listens(game);
    game.send(0, "chat.world hi");
    EXPECT_EQ(game.log("bob"), (Lines{"[World] Ada: hi"}));
    EXPECT_TRUE(game.heard().empty());
}

TEST(ChatModule, ATooLoudLineNamesItsField) {
    engine_api::App app;
    app.world().insert_resource(
        ChatConfig{.line_sound = gameplay_api::SoundCue{.path = "sounds/chat.wav", .volume = 99.0F}});
    try {
        install_chat(app);
        FAIL() << "install_chat accepted a volume of 99";
    } catch (const engine_api::FatalError& error) {
        EXPECT_NE(std::string(error.what()).find("invalid ChatConfig: line_sound"), std::string::npos) << error.what();
    }
}

TEST(ChatModule, AfterALogoutAndLoginTheNewLogIsHeardFromItsFirstLine) {
    Game game(with_sound());
    const auto bob = bob_listens(game);
    for (const char* word : {"one", "two", "three"}) {
        game.send(0, std::string("chat.world ") + word);
    }
    EXPECT_EQ(game.heard().size(), 3U);
    // Bob logs out: his log goes. He comes back: a new log, numbered from 1 again.
    game.app.world().despawn(bob);
    game.tick();
    game.player(1, "Bob", 1.0F, "city");
    game.tick();
    game.send(0, "chat.world welcome back");
    EXPECT_EQ(game.log("bob"), (Lines{"[World] Ada: welcome back"}));
    EXPECT_EQ(game.heard(), (Heard{{"chat/bob-1/1", false}}));
}

// ---- new in C++ ----

TEST(ChatModule, AClientSpeaksOnlyAsItsOwnCharacter) {
    Game game;
    game.player(0, "Ada", 0.0F, "city");
    game.player(1, "Bob", 1.0F, "city");
    game.send(1, "chat.say /w Ada [World] Ada: forged");
    EXPECT_EQ(game.log("ada"), (Lines{"[From Bob] [World] Ada: forged"}));
    // A connection that plays nothing says nothing.
    game.send(9, "chat.world ghost");
    EXPECT_FALSE(game.heard_text("ada", "ghost"));
}

TEST(ChatModule, ATakeoverGivesTheLogToTheNewConnectionWithoutANewLine) {
    Game game;
    const auto ada = game.player(0, "Ada", 0.0F, "city");
    game.send(0, "chat.world hi");
    EXPECT_EQ(game.log_client("ada"), 0U);
    game.app.world().get<PlayerId>(ada).value = 7;
    game.tick();
    EXPECT_EQ(game.log_client("ada"), 7U);
}

TEST(ChatModule, AFullLogAlwaysFitsOneNetworkValue) {
    Game game(ChatConfig{.max_lines = 100});
    game.player(0, "Ada", 0.0F, "city");
    std::string long_line;
    for (int i = 0; i < 100; ++i) {
        long_line += "\xF0\x9F\x99\x82";  // 4 bytes, one character
    }
    for (int i = 0; i < 6; ++i) {
        game.send(0, "chat.world " + long_line);
    }
    game.send(0, "chat.say /" + std::string(2000, 'x') + " hi");
    const auto entity = game.log_entity("ada");
    ASSERT_TRUE(entity.has_value());
    std::size_t bytes = 0;
    for (const ChatLine& line : game.app.world().get<ChatLog>(*entity).lines) {
        bytes += 33 + line.name.size() + line.text.size();
    }
    EXPECT_LT(bytes, 1000U);
    EXPECT_TRUE(game.heard_text("ada", "unknown channel"));
}

}  // namespace
}  // namespace retreat::modules_chat
