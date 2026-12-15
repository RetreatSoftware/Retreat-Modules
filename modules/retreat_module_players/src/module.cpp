#include "retreat_module_players/module.hpp"

#include <algorithm>
#include <cmath>
#include <expected>

#include "retreat_coresdk_math/scalar.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/number_text.hpp"
#include "retreat_engine_api/physics_body.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_engine_api/tick_messages.hpp"
#include "retreat_engine_api/transform.hpp"

namespace retreat::modules_players {

namespace {

using engine_api::World;

// Distance between neighbouring spawn points (a row fits on the sandbox ground), and points per row.
constexpr float spawn_spacing = 1.5F;
constexpr std::uint32_t spawn_per_row = 5;

void spawn_players_for_new_clients(World& world) {
    for (const auto& joined : world.resource<engine_api::TickMessages<engine_api::NetClientJoined>>().read()) {
        // Fails only while the name is in use; the server never gives a client id twice.
        const auto entity = world.spawn_named(player_name(joined.client_id));
        if (!entity) {
            continue;
        }
        world.add<engine_api::PhysicsBody>(*entity, engine_api::PhysicsBody::dynamic_cube(1.0F));
        world.add<engine_api::Transform>(*entity,
                                         engine_api::Transform{.translation = spawn_position(joined.client_id)});
    }
}

void remove_players_of_left_clients(World& world) {
    for (const auto& left : world.resource<engine_api::TickMessages<engine_api::NetClientLeft>>().read()) {
        // Retired by the engine, not despawned: a client may still rewind past this tick.
        if (const auto entity = world.find_by_name(player_name(left.client_id))) {
            world.add<engine_api::RemovePhysicsBody>(*entity);
        }
    }
}

// Client side: one `player.move` line per tick while a movement key is held.
void queue_held_movement(World& world) {
    const auto& actions = world.resource<engine_api::InputActions>();
    const auto [x, z] = held_movement(actions.is_held("player_left"), actions.is_held("player_right"),
                                      actions.is_held("player_forward"), actions.is_held("player_back"));
    if (x != 0.0F || z != 0.0F) {
        world.resource<engine_api::NetInputQueue>().push("player.move " + engine_api::display_number(x) + " " +
                                                         engine_api::display_number(z));
    }
}

engine_api::CommandResult move_command(World& world, const engine_api::CommandArgs& args) {
    if (const auto expected = args.expect_count(2); !expected) {
        return std::unexpected(expected.error());
    }
    const auto x = args.parse<float>(0, "x");
    if (!x) {
        return std::unexpected(x.error());
    }
    const auto z = args.parse<float>(1, "z");
    if (!z) {
        return std::unexpected(z.error());
    }
    if (!(std::isfinite(*x) && std::isfinite(*z))) {
        return std::unexpected(args.failure("<x> and <z> must be finite numbers, got " +
                                            engine_api::display_number(*x) + " and " + engine_api::display_number(*z)));
    }
    const auto sender = world.resource<engine_api::NetCommandSender>().client_id;
    if (!sender.has_value()) {
        return std::unexpected(args.failure(
            "this command moves the player who sent it; run it from a network client with `net.send player.move <x> "
            "<z>`"));
    }
    const std::string wanted = player_name(*sender);
    const auto player = world.find_by_name(wanted);
    if (!player) {
        return std::unexpected(
            args.failure("there is no body `" + wanted + "` yet (it is created when the client joins)"));
    }
    coresdk_math::Vec3 change{coresdk_math::clamp(*x, -max_move_per_command, max_move_per_command), 0.0F,
                              coresdk_math::clamp(*z, -max_move_per_command, max_move_per_command)};
    // Several commands in one tick add up.
    if (const auto* pending = world.try_get<engine_api::PhysicsVelocityChange>(*player)) {
        change = pending->value + change;
    }
    world.add<engine_api::PhysicsVelocityChange>(*player, engine_api::PhysicsVelocityChange{.value = change});
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

std::string player_name(std::uint32_t client_id) {
    return "player_" + std::to_string(client_id);
}

coresdk_math::Vec3 spawn_position(std::uint32_t client_id) {
    const auto column = static_cast<float>(client_id % spawn_per_row);
    const std::uint32_t whole_rows = client_id / spawn_per_row;
    const auto row = static_cast<float>(whole_rows);
    return {(column - 2.0F) * spawn_spacing, spawn_height, 2.0F + row * spawn_spacing};
}

std::pair<float, float> held_movement(bool left, bool right, bool forward, bool back) {
    const auto axis = [](bool negative, bool positive) {
        if (negative == positive) {
            return 0.0F;
        }
        return positive ? held_move_per_tick : -held_move_per_tick;
    };
    return {axis(left, right), axis(forward, back)};
}

void install_players(engine_api::App& app) {
    engine_api::add_net_contract(app);
    engine_api::add_input_contract(app);
    engine_api::register_command(app, "player.move", "player.move <x> <z>", &move_command);
    engine_api::allow_client_command(app, "player.move");
    engine_api::register_action(app, {.id = "player_left",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::ArrowLeft}});
    engine_api::register_action(app, {.id = "player_right",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::ArrowRight}});
    engine_api::register_action(app, {.id = "player_forward",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::ArrowUp}});
    engine_api::register_action(app, {.id = "player_back",
                                      .command_line = std::string(engine_api::held_only),
                                      .default_keys = {engine_api::InputKey::ArrowDown}});
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("players.spawn", &spawn_players_for_new_clients));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("players.remove", &remove_players_of_left_clients));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("players.queue_held_movement", &queue_held_movement,
                                           {std::string(engine_api::input_actions_set)}));
}

}  // namespace retreat::modules_players
