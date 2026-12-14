// Command helpers every module that takes player input needs (port of `acting.rs`): who a command acts for, how a
// refusal is answered, and how this machine's input becomes a command line.
#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_gameplay_api/player.hpp"

namespace retreat::gameplay_api {

// The player a command acts for: who sent it, otherwise this machine's player.
[[nodiscard]] std::expected<PlayerId, engine_api::CommandError> actor(engine_api::World& world,
                                                                      const engine_api::CommandArgs& args);

// A refusal: normal for a network input (it can cross a death or a reload), an error in a script.
[[nodiscard]] engine_api::CommandResult refused(engine_api::World& world, const engine_api::CommandArgs& args,
                                                std::string_view why);

// The character of `player`, if there is one (retired characters do not count).
[[nodiscard]] std::optional<engine_api::Entity> character_of(engine_api::World& world, PlayerId player);

// Sends this machine's input line to the server, or runs it here without a network. Not from inside a command handler
// without a network: a command never runs another command (call the handler directly).
void issue(engine_api::World& world, std::string line);

// Where a player request command goes (the crawler's routing rule, see CLAUDE.md).
enum class Route : std::uint8_t {
    // A network client's own request: send it to the server and do nothing else.
    SendToServer,
    // A network client running its own request as a prediction: the server decides, so nothing.
    Ignore,
    // The server, or a game without a network: decide, for the sender.
    Decide
};

// The route of the command being run now.
[[nodiscard]] Route route(engine_api::World& world);

// Routes the command line that is being run (see route): true when this machine decides it, false when it was sent to
// the server or is a client's prediction (nothing to do).
[[nodiscard]] bool route_request(engine_api::World& world, std::string line);

}  // namespace retreat::gameplay_api
