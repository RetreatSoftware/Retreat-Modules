#include "retreat_gameplay_api/acting.hpp"

#include <iostream>
#include <utility>

#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/retired.hpp"
#include "retreat_gameplay_api/local_player.hpp"

namespace retreat::gameplay_api {

std::expected<PlayerId, engine_api::CommandError> actor(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto sender = world.resource<engine_api::NetCommandSender>().client_id) {
        return PlayerId{.value = *sender};
    }
    const auto local = local_player_id(world.resource<engine_api::NetLocalClient>(), world.resource<SoloPlayer>());
    if (!local) {
        return std::unexpected(args.failure("this machine has no player; send it from a client or use spawn.solo"));
    }
    return *local;
}

engine_api::CommandResult refused(engine_api::World& world, const engine_api::CommandArgs& args, std::string_view why) {
    if (world.resource<engine_api::NetCommandSender>().client_id.has_value()) {
        return engine_api::CommandOutcome::proceed();
    }
    return std::unexpected(args.failure(why));
}

std::optional<engine_api::Entity> character_of(engine_api::World& world, PlayerId player) {
    std::optional<engine_api::Entity> found;
    world.for_each_named_in_name_order<const PlayerId>([&](engine_api::Entity entity, const PlayerId& id) {
        if (!found && id == player && !world.has<engine_api::RetiredEntity>(entity)) {
            found = entity;
        }
    });
    return found;
}

void issue(engine_api::World& world, std::string line) {
    auto& queue = world.resource<engine_api::NetInputQueue>();
    if (queue.accepting) {
        queue.push(std::move(line));
    } else if (const auto result = engine_api::run_command_line(world, line); !result) {
        // The contract has no logger (engine_core's is not linked by modules); stderr, like the engine log's echo.
        std::cerr << "warning: " << result.error().message << '\n';
    }
}

Route route(engine_api::World& world) {
    const bool is_client = world.resource<engine_api::NetInputQueue>().accepting;
    const bool sent = world.resource<engine_api::NetCommandSender>().client_id.has_value();
    if (!is_client) {
        return Route::Decide;
    }
    return sent ? Route::Ignore : Route::SendToServer;
}

bool route_request(engine_api::World& world, std::string line) {
    switch (route(world)) {
        case Route::SendToServer:
            world.resource<engine_api::NetInputQueue>().push(std::move(line));
            return false;
        case Route::Ignore:
            return false;
        case Route::Decide:
            break;
    }
    return true;
}

}  // namespace retreat::gameplay_api
