// Accounts over the network with latency, jitter and loss (new in C++; the Rust build checked them in the
// Dungeon-Crawler testbed): login by token, character choice, logout, a quick second login and a disconnect. A real
// server and clients joined by the engine's in-process network (NetHarness). Accounts are made up.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_netcore/harness.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_module_account/module.hpp"

namespace retreat::modules_account {
namespace {

void account_game(engine_api::App& app) {
    app.insert_resource(engine_store::RecordStore::in_memory());
    install_account(app);
}

[[nodiscard]] std::string run_line(engine_api::App& app, const std::string& line) {
    const auto result = engine_api::run_command_line(app.world(), line);
    return result ? std::string{} : result.error().message;
}

[[nodiscard]] std::vector<AccountSession> sessions(engine_api::App& app) {
    std::vector<AccountSession> found;
    for (const engine_api::Entity entity : app.world().holders_of<AccountSession>()) {
        if (!app.world().has<engine_api::RemoveNetEntity>(entity) &&
            !app.world().has<engine_api::RetiredEntity>(entity)) {
            found.push_back(app.world().get<AccountSession>(entity));
        }
    }
    return found;
}

[[nodiscard]] engine_netcore::HarnessConfig lossy() {
    engine_netcore::HarnessConfig config;
    // A short lossy link (1 tick, one of jitter: lines still swap places): a test takes 0.1 s, so it cannot simulate
    // seconds.
    config.up = {.latency_ticks = 1, .jitter_ticks = 1, .loss = 0.05F};
    config.down = config.up;
    config.margin_ticks = 2;
    return config;
}

// Steps until `line` succeeds on `app`; false after 300 ticks.
[[nodiscard]] bool until(engine_netcore::NetHarness& harness, engine_api::App& app, const std::string& line) {
    for (int tick = 0; tick < 300; ++tick) {
        if (run_line(app, line).empty()) {
            return true;
        }
        harness.step();
    }
    return false;
}

TEST(AccountNetwork, LoginCharacterChoiceLogoutAndDisconnect) {
    engine_netcore::NetHarness harness(lossy(), 1, &account_game);
    engine_api::App& server = harness.server_app();
    engine_api::App& client = harness.client_app(0);
    harness.run(8);
    EXPECT_FALSE(harness.client(0).joined()) << "the client waits for a login name";
    ASSERT_EQ(run_line(client, "account.login Alice"), "");
    ASSERT_TRUE(until(harness, client, "assert.account_screen characters"));
    ASSERT_EQ(run_line(client, "account.create Bob"), "");
    ASSERT_TRUE(until(harness, client, "assert.account_characters me Bob"));
    ASSERT_EQ(run_line(client, "account.play alice-1"), "");
    ASSERT_TRUE(until(harness, client, "assert.account_screen playing"));
    ASSERT_EQ(sessions(server).size(), 1U);
    EXPECT_EQ(sessions(server)[0].account.value, "alice");
    // Log out and play again at once.
    ASSERT_EQ(run_line(client, "account.logout"), "");
    ASSERT_EQ(run_line(client, "account.play alice-1"), "");
    ASSERT_TRUE(until(harness, client, "assert.account_screen playing"));
    harness.client(0).close(client.world());
    for (int tick = 0; tick < 300 && !sessions(server).empty(); ++tick) {
        harness.step();
    }
    EXPECT_TRUE(sessions(server).empty());
}

TEST(AccountNetwork, ASecondLoginTakesThePlayingSessionOverAndOthersStaySeparate) {
    engine_netcore::NetHarness harness(lossy(), 3, &account_game);
    engine_api::App& server = harness.server_app();
    ASSERT_EQ(run_line(harness.client_app(0), "account.login Alice"), "");
    ASSERT_EQ(run_line(harness.client_app(2), "account.login Mallory"), "");
    ASSERT_TRUE(until(harness, harness.client_app(0), "assert.account_screen characters"));
    ASSERT_TRUE(until(harness, harness.client_app(2), "assert.account_screen characters"));
    ASSERT_EQ(run_line(harness.client_app(0), "account.create Bob"), "");
    ASSERT_TRUE(until(harness, harness.client_app(0), "assert.account_characters me Bob"));
    ASSERT_EQ(run_line(harness.client_app(0), "account.play alice-1"), "");
    ASSERT_TRUE(until(harness, harness.client_app(0), "assert.account_screen playing"));
    // Another account asks for Alice's character: refused.
    ASSERT_EQ(run_line(harness.client_app(2), "account.play alice-1"), "");
    ASSERT_EQ(run_line(harness.client_app(2), "account.delete alice-1"), "");
    harness.run(8);  // the refused lines arrive
    // The same name from another machine takes the session over, still playing.
    ASSERT_EQ(run_line(harness.client_app(1), "account.login ALICE"), "");
    ASSERT_TRUE(until(harness, harness.client_app(1), "assert.account_screen playing"));
    ASSERT_EQ(run_line(harness.client_app(1), "assert.account_playing me Bob"), "");
    for (int tick = 0; tick < 120 && sessions(server).size() != 2U; ++tick) {
        harness.step();
    }
    harness.run(6);  // a session that was to go too would be gone by now
    const auto live = sessions(server);
    ASSERT_EQ(live.size(), 2U);
    std::size_t of_alice = 0;
    for (const AccountSession& session : live) {
        if (session.account.value == "alice") {
            ++of_alice;
            EXPECT_EQ(session.playing.value_or(gameplay_api::CharacterId{}).value, "alice-1");
        } else {
            EXPECT_FALSE(session.playing.has_value());
        }
    }
    EXPECT_EQ(of_alice, 1U);
}

}  // namespace
}  // namespace retreat::modules_account
