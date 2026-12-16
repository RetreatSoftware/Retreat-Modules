// What the party module's source files share (not public).
#pragma once

#include <cstdint>
#include <optional>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/account.hpp"
#include "retreat_module_party/module.hpp"

namespace retreat::modules_party::detail {

inline constexpr const char* panel = "party";

// Whether this machine's player asked for the "Party" panel (UI state of this machine).
struct PanelWanted {
    bool wanted = false;
};

// When the shown refusal arrived (real time), so it goes after `notice_seconds` (this machine's UI state).
struct NoticeShown {
    std::optional<std::uint32_t> serial;
    float since = 0.0F;
};

// A member's mark as one viewer sees it (server only: tells the marks apart from other markers).
struct PartyMark {
    gameplay_api::CharacterId member;
};

// This machine's player's party view.
[[nodiscard]] std::optional<PartyView> own_view(engine_api::World& world);

// Fixed tick, where the game is decided: book, `PartyMember` on bodies, views and marks.
void keep_parties(engine_api::World& world);
// Every frame: the panel and the HUD line.
void show_party(engine_api::World& world);

engine_api::CommandResult invite_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult accept_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult decline_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult leave_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult kick_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult toggle_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_members_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_invited_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_notice_command(engine_api::World& world, const engine_api::CommandArgs& args);

}  // namespace retreat::modules_party::detail
