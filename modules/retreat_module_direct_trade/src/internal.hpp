// Shared by the direct_trade sources (not a public header).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/world.hpp"
#include "retreat_gameplay_api/item_world.hpp"
#include "retreat_module_direct_trade/module.hpp"

namespace retreat::modules_direct_trade {

// Commands, systems and the sound of the module; each is registered by install_direct_trade.
engine_api::CommandResult request_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult accept_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult decline_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult put_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult confirm_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult cancel_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult toggle_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_partner_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_offered_command(engine_api::World& world, const engine_api::CommandArgs& args);
engine_api::CommandResult assert_notice_command(engine_api::World& world, const engine_api::CommandArgs& args);
void run_trades(engine_api::World& world);
void show_trade(engine_api::World& world);
void play_trade_sounds(engine_api::World& world);

// The last refusal or problem of each character (by id) and its serial (server only).
struct TradeNotices {  // NOLINT(bugprone-exception-escape): MSVC's std::map allocates when moved
    std::map<std::string, std::pair<std::string, std::uint32_t>> by_character;
};
// How many trades each playing character finished (server only; written into its TradeState::trades_done).
struct TradeSwaps {  // NOLINT(bugprone-exception-escape): MSVC's std::map allocates when moved
    std::map<std::string, std::uint32_t> by_character;
};
// Whether this machine's player asked for the "Trade" panel (UI state of this machine).
struct PanelWanted {
    bool wanted = false;
};
// The notice this machine shows and when it first saw it (UI state of this machine).
struct NoticeSince {
    std::optional<std::pair<std::uint32_t, std::uint64_t>> serial_and_ns;
};
// Which real offered item a copy in a partner's view shows (server only).
struct OfferCopy {
    gameplay_api::ItemUid real;
};
// On a trade state entity (this machine only, not sent): the trades this machine has already heard.
struct TradesHeard {
    std::uint32_t done = 0;
};

}  // namespace retreat::modules_direct_trade
