#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/tick_messages.hpp"
#include "retreat_engine_api/transform.hpp"
#include "retreat_module_players/module.hpp"

// Replaces the Rust tests of crates/retreat_module_players (src/lib.rs and tests/).
namespace retreat::modules_players {
namespace {

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    Harness() {
        install_players(app);
        EXPECT_TRUE(app.finish().has_value());
    }
    void tick() {
        app.run_schedule(engine_api::Schedule::FixedUpdate);
    }
    // Delivers the joins and leaves to one tick.
    void clients(const std::vector<std::uint32_t>& joined, const std::vector<std::uint32_t>& left = {}) {
        auto& joins = world().resource<engine_api::TickMessages<engine_api::NetClientJoined>>();
        auto& leaves = world().resource<engine_api::TickMessages<engine_api::NetClientLeft>>();
        for (const std::uint32_t id : joined) {
            joins.write({.client_id = id});
        }
        for (const std::uint32_t id : left) {
            leaves.write({.client_id = id});
        }
        joins.publish();
        leaves.publish();
        tick();
        joins.publish();
        leaves.publish();
    }
    void sender(std::uint32_t id) {
        world().resource<engine_api::NetCommandSender>().client_id = id;
    }
    engine_api::Entity body(std::uint32_t id) {
        return world().find_by_name(player_name(id)).value_or(engine_api::Entity{});
    }
    coresdk_math::Vec3 change(std::uint32_t id) {
        return world().get<engine_api::PhysicsVelocityChange>(body(id)).value;
    }
    void hold(const std::vector<engine_api::InputKey>& held) {
        world().resource<engine_api::InputActions>().update_held(
            [&](engine_api::InputKey key) { return std::ranges::find(held, key) != held.end(); });
    }
};

TEST(Players, HeldKeysMakeAMovementAndOppositeKeysCancel) {
    EXPECT_EQ(held_movement(false, false, false, false), std::make_pair(0.0F, 0.0F));
    EXPECT_EQ(held_movement(true, false, false, false), std::make_pair(-held_move_per_tick, 0.0F));
    EXPECT_EQ(held_movement(false, true, true, false), std::make_pair(held_move_per_tick, -held_move_per_tick));
    EXPECT_EQ(held_movement(true, true, true, true), std::make_pair(0.0F, 0.0F));
}

TEST(Players, HeldMoveIsStrongEnoughToSlideAndGentleEnoughToStayOnTheGround) {
    static_assert(held_move_per_tick >= 0.15F && held_move_per_tick <= 0.2F);
    static_assert(held_move_per_tick <= max_move_per_command);
}

TEST(Players, PlayersSpawnOnDistinctPoints) {
    for (std::uint32_t first = 0; first < 12; ++first) {
        EXPECT_EQ(spawn_position(first).y, spawn_height);
        for (std::uint32_t other = first + 1; other < 12; ++other) {
            const auto apart = spawn_position(first) - spawn_position(other);
            EXPECT_GT(std::hypot(apart.x, apart.z), 1.0F);
        }
    }
}

TEST(Players, AJoiningClientGetsABodyAtItsSpawnPointAndALeavingClientLosesIt) {
    Harness game;
    game.clients({2});
    const auto body = game.body(2);
    ASSERT_TRUE(game.world().has<engine_api::PhysicsBody>(body));
    EXPECT_EQ(game.world().get<engine_api::Transform>(body).translation.x, spawn_position(2).x);
    EXPECT_FALSE(game.world().find_by_name(player_name(1)).has_value()) << "only the joining client gets a body";
    game.clients({}, {2});
    // Removal is deferred to the engine: the body asks to be removed instead of being despawned.
    EXPECT_TRUE(game.world().has<engine_api::RemovePhysicsBody>(body));
}

TEST(Players, TheMoveCommandActsOnTheSenderAndAddsUpWithinATick) {
    Harness game;
    game.clients({0, 1});
    game.sender(1);
    EXPECT_EQ(game.run("player.move 0.25 0"), "");
    EXPECT_EQ(game.run("player.move 0.125 -0.25"), "");
    EXPECT_EQ(game.change(1).x, 0.375F);
    EXPECT_EQ(game.change(1).z, -0.25F);
    EXPECT_FALSE(game.world().has<engine_api::PhysicsVelocityChange>(game.body(0)));
}

TEST(Players, OneCommandCannotLaunchABody) {
    Harness game;
    game.clients({0});
    game.sender(0);
    EXPECT_EQ(game.run("player.move 1000 -1000"), "");
    EXPECT_EQ(game.change(0).x, max_move_per_command);
    EXPECT_EQ(game.change(0).z, -max_move_per_command);
}

TEST(Players, ErrorsNameTheCommandTheValueAndTheFix) {
    Harness game;
    const auto has = [](const std::string& error, const char* part) { return error.find(part) != std::string::npos; };
    EXPECT_TRUE(has(game.run("player.move 1 0"), "moves the player who sent it"));
    game.sender(7);
    EXPECT_TRUE(has(game.run("player.move 1 0"), "no body `player_7` yet"));
    EXPECT_TRUE(has(game.run("player.move nan 0"), "must be finite"));
    EXPECT_TRUE(has(game.run("player.move 1"), "usage: player.move <x> <z>"));
}

TEST(Players, TheCommandIsAllowedForClients) {
    Harness game;
    EXPECT_TRUE(game.world().resource<engine_api::NetAllowedCommands>().ids.contains("player.move"));
}

TEST(Players, HeldKeysQueueOneMoveLinePerTickOnlyInANetworkClient) {
    Harness game;
    game.hold({engine_api::InputKey::ArrowRight, engine_api::InputKey::ArrowUp});
    auto& queue = game.world().resource<engine_api::NetInputQueue>();
    game.tick();
    EXPECT_TRUE(queue.lines.empty()) << "not a client: lines are dropped";
    queue.accepting = true;
    game.tick();
    game.tick();
    const std::string line = "player.move 0.1875 -0.1875";
    EXPECT_EQ(queue.lines, (std::vector<std::string>{line, line}));
    queue.lines.clear();
    game.hold({});
    game.tick();
    EXPECT_TRUE(queue.lines.empty());
}

}  // namespace
}  // namespace retreat::modules_players
