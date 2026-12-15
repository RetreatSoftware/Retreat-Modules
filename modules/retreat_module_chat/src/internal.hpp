// What the chat module's source files share (not public).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_module_chat/module.hpp"

namespace retreat::modules_chat::detail {

inline constexpr const char* panel = "chat";

// When each character last spoke, in server ticks (server only, not simulation state). Keyed by character id.
struct ChatRates {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    std::uint64_t clock = 0;
    std::map<std::string, std::vector<std::uint64_t>> sent;
};

// The newest line serial this machine has heard, per character (this machine's state).
struct ChatHeard {  // NOLINT(bugprone-exception-escape): the implicit move of std::map may allocate
    std::map<std::string, std::uint32_t> newest;
};

// The log of this machine's player: empty when not playing; an empty log when playing without one yet.
[[nodiscard]] std::optional<std::optional<ChatLog>> own_log(engine_api::World& world);

// Fixed tick, where the game is decided: the rate clock counts, logs stay private to their character's player, and
// logs of characters that stopped playing go.
void keep_logs(engine_api::World& world);
// Every tick on every machine: the sound of a new line.
void play_chat_sounds(engine_api::World& world);
// Every frame: the chat field while playing and the newest lines as HUD rows.
void show_chat(engine_api::World& world);

engine_api::CommandResult say_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult world_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult local_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult party_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult whisper_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_line_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_no_line_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_chat::detail
