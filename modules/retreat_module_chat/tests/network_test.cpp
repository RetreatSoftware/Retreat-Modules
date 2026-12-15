// Chat over the network with latency, jitter and loss (new in C++; the Rust build checked it in the Dungeon-Crawler
// testbed): every channel reaches exactly its players' machines and whispers stay private. A real server and clients
// joined by the engine's in-process network (NetHarness). The bodies are made by the test, as the account and spawn
// modules would.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_gameplay_api/area.hpp"
#include "retreat_gameplay_api/player.hpp"
#include "retreat_gameplay_api/social.hpp"
#include "retreat_module_chat/module.hpp"

namespace retreat::modules_chat {
namespace {

void chat_game(engine_api::App& app) {
    engine_api::add_ui_grid_contract(app);
    install_chat(app);
}

[[nodiscard]] std::string run_line(engine_api::App& app, const std::string& line) {
    const auto result = engine_api::run_command_line(app.world(), line);
    return result ? std::string{} : result.error().message;
}

[[nodiscard]] bool until(engine_netcore::NetHarness& harness, engine_api::App& app, const std::string& line) {
    for (int tick = 0; tick < 900; ++tick) {
        if (run_line(app, line).empty()) {
            return true;
        }
        harness.step();
    }
    return false;
}

engine_api::Entity add_body(engine_api::App& server, std::uint32_t player, const std::string& name,
                            const std::string& lower, float x, const std::string& area) {
    engine_api::World& world = server.world();
    const auto body = world.spawn_named("character_" + lower + "-1_1").value_or(engine_api::Entity{});
    world.add<gameplay_api::PlayerId>(body, gameplay_api::PlayerId{.value = player});
    world.add<gameplay_api::PlayingCharacter>(
        body, gameplay_api::PlayingCharacter{.id = {.value = lower + "-1"}, .name = name, .account = {.value = lower}});
    world.add<engine_api::Transform>(body, engine_api::Transform{.translation = gameplay_api::Vec3{x, 0.9F, 0.0F}});
    world.add<gameplay_api::InArea>(body, gameplay_api::InArea{.area = {.value = area}});
    return body;
}

TEST(ChatNetwork, EveryChannelReachesExactlyItsPlayersAndWhispersStayPrivate) {
    engine_netcore::HarnessConfig config;
    config.up = {.latency_ticks = 4, .jitter_ticks = 2, .loss = 0.05F};
    config.down = config.up;
    config.margin_ticks = 4;
    engine_netcore::NetHarness harness(config, 3, &chat_game);
    ASSERT_TRUE(harness.run_until_joined(900));
    engine_api::App& server = harness.server_app();
    engine_api::App& ada = harness.client_app(0);
    engine_api::App& bob = harness.client_app(1);
    engine_api::App& cid = harness.client_app(2);
    const auto ada_body = add_body(server, harness.client(0).id(), "Ada", "ada", 0.0F, "city");
    const auto bob_body = add_body(server, harness.client(1).id(), "Bob", "bob", 10.0F, "city");
    add_body(server, harness.client(2).id(), "Cid", "cid", 60.0F, "city");
    server.world().add<gameplay_api::PartyMember>(ada_body, gameplay_api::PartyMember{.party = 1});
    server.world().add<gameplay_api::PartyMember>(bob_body, gameplay_api::PartyMember{.party = 1});
    // The clients need their own bodies to have a log to read.
    ASSERT_TRUE(until(harness, ada, "assert.chat_no_line nothing"));
    ASSERT_TRUE(until(harness, bob, "assert.chat_no_line nothing"));
    ASSERT_TRUE(until(harness, cid, "assert.chat_no_line nothing"));

    ASSERT_EQ(run_line(ada, "chat.say hello all"), "");
    ASSERT_TRUE(until(harness, cid, "assert.chat_line [World] Ada: hello all"));
    ASSERT_EQ(run_line(ada, "chat.say /l near only"), "");
    ASSERT_EQ(run_line(ada, "chat.say /p party only"), "");
    ASSERT_EQ(run_line(ada, "chat.say /w Bob secret"), "");
    ASSERT_TRUE(until(harness, bob, "assert.chat_line [From Ada] secret"));
    ASSERT_TRUE(until(harness, ada, "assert.chat_line [To Bob] secret"));
    // A last world line marks that everything before it has arrived.
    ASSERT_EQ(run_line(ada, "chat.say done"), "");
    ASSERT_TRUE(until(harness, cid, "assert.chat_line [World] Ada: done"));
    EXPECT_EQ(run_line(bob, "assert.chat_line [Local] Ada: near only"), "");
    EXPECT_EQ(run_line(bob, "assert.chat_line [Party] Ada: party only"), "");
    EXPECT_EQ(run_line(cid, "assert.chat_no_line near only"), "");
    EXPECT_EQ(run_line(cid, "assert.chat_no_line party only"), "");
    EXPECT_EQ(run_line(cid, "assert.chat_no_line secret"), "");
    // Cid's machine holds only its own log: nothing of the others was ever sent to it.
    std::size_t logs = 0;
    for (const engine_api::Entity entity : cid.world().holders_of<ChatLog>()) {
        ++logs;
        EXPECT_EQ(cid.world().get<ChatLog>(entity).character.value, "cid-1");
    }
    EXPECT_EQ(logs, 1U);
}

}  // namespace
}  // namespace retreat::modules_chat
