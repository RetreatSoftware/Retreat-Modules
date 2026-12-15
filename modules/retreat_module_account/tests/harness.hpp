// A world server without a network (or with hand-written joins and leaves) for the account tests.
#pragma once

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/tick_messages.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_store/record_store.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_account/module.hpp"

namespace retreat::modules_account::testing {

using engine_store::RecordKey;
using gameplay_api::PlayerId;

// Apps on one shared store are the worlds of one game.
class Game {
public:
    explicit Game(engine_store::RecordStore store = engine_store::RecordStore::in_memory(),
                  std::optional<AccountConfig> config = std::nullopt) {
        app.world().insert_resource(std::move(store));
        if (config) {
            app.world().insert_resource(*config);
        }
        install_account(app);
        const auto finished = app.finish();
        EXPECT_TRUE(finished.has_value());
    }

    [[nodiscard]] std::string error_of(const std::string& line) {
        const auto result = engine_api::run_command_line(app.world(), line);
        return result ? std::string{} : result.error().message;
    }
    void ok(const std::string& line) {
        EXPECT_EQ(error_of(line), "") << line;
    }

    // Runs `line` as the input of connection `client`, as the server does.
    [[nodiscard]] std::string as_client(std::uint32_t client, const std::string& line) {
        app.world().resource<engine_api::NetCommandSender>().client_id = client;
        std::string error = error_of(line);
        app.world().resource<engine_api::NetCommandSender>().client_id = std::nullopt;
        return error;
    }

    // One tick; entities marked for removal go (the network layer does it in a real game).
    void tick() {
        app.run_fixed_tick();
        for (const engine_api::Entity entity : app.world().holders_of<engine_api::RemoveNetEntity>()) {
            app.world().despawn(entity);
        }
    }

    // The live sessions, by player id.
    [[nodiscard]] std::vector<AccountSession> sessions() {
        std::vector<AccountSession> found;
        engine_api::World& world = app.world();
        for (const engine_api::Entity entity : world.holders_of<AccountSession>()) {
            if (!world.has<engine_api::RemoveNetEntity>(entity) && !world.has<engine_api::RetiredEntity>(entity)) {
                found.push_back(world.get<AccountSession>(entity));
            }
        }
        std::ranges::sort(found, {}, [](const AccountSession& session) { return session.player.value; });
        return found;
    }
    [[nodiscard]] AccountSession session(std::uint32_t player) {
        for (const AccountSession& session : sessions()) {
            if (session.player == PlayerId{.value = player}) {
                return session;
            }
        }
        ADD_FAILURE() << "player " << player << " has no session";
        return {};
    }

    // The saved record data of `owner` (null when there is none).
    [[nodiscard]] engine_store::Json saved(const std::string& owner) {
        const auto record =
            app.world().resource<engine_store::RecordStore>().read(RecordKey{.owner = owner, .part = "account"});
        EXPECT_TRUE(record.has_value());
        if (!record || !record->has_value()) {
            return {};
        }
        return (*record)->data;
    }

    // Client `client` joined with the player id `player_id`; one tick opens its session.
    void join(std::uint32_t client, const std::string& player_id) {
        app.world().resource<engine_api::NetPlayerIds>().by_client[client] = player_id;
        app.world().resource<engine_api::TickMessages<engine_api::NetClientJoined>>().write({.client_id = client});
        tick();
    }

    engine_api::App app;
};

}  // namespace retreat::modules_account::testing
