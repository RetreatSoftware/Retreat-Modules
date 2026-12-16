// Installs direct trade (port of `lib.rs`'s plugin).
#include <array>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_direct_trade {

namespace api = engine_api;

std::expected<void, gameplay_api::GameplayError> DirectTradeConfig::validate() const {
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&done_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        return std::unexpected(gameplay_api::invalid_data("done_sound: " + valid.error().message));
    }
    return {};
}

std::string trade_state_name(const gameplay_api::CharacterId& character) {
    return "trade_state_" + character.value;
}

void install_direct_trade(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::add_ui_grid_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<DirectTradeConfig>().validate(); !valid) {
        throw api::FatalError("invalid DirectTradeConfig: " + valid.error().message);
    }
    world.init_resource<TradeSwaps>();
    world.init_resource<TradeBook>();
    world.init_resource<TradeNotices>();
    world.init_resource<PanelWanted>();
    world.init_resource<NoticeSince>();
    api::register_net_state<TradeState>(world);
    api::register_command(app, "trade.request", "trade.request <name>", &request_command);
    api::register_command(app, "trade.accept", "trade.accept", &accept_command);
    api::register_command(app, "trade.decline", "trade.decline", &decline_command);
    api::register_command(app, "trade.put", "trade.put <uid> <x> <y> <0|1>", &put_command);
    api::register_command(app, "trade.confirm", "trade.confirm [offer signature]", &confirm_command);
    api::register_command(app, "trade.cancel", "trade.cancel", &cancel_command);
    api::allow_client_command(app, "trade.request");
    api::allow_client_command(app, "trade.accept");
    api::allow_client_command(app, "trade.decline");
    api::allow_client_command(app, "trade.put");
    api::allow_client_command(app, "trade.confirm");
    api::allow_client_command(app, "trade.cancel");
    api::register_command(app, "trade.toggle", "trade.toggle", &toggle_command);
    api::register_command(app, "assert.trade_partner", "assert.trade_partner <name|nobody>", &assert_partner_command);
    api::register_command(app, "assert.trade_offered", "assert.trade_offered <count>", &assert_offered_command);
    api::register_command(app, "assert.trade_notice", "assert.trade_notice <text...>", &assert_notice_command);
    api::register_action(app,
                         {.id = "trade_toggle", .command_line = "trade.toggle", .default_keys = {api::InputKey::T}});
    api::register_panel(app, {.id = std::string(panel_id),
                              .title = "Trade ({key:trade_toggle})",
                              .anchor = api::PanelAnchor::TopRight,
                              .direction = api::PanelDirection::Column,
                              .entries = {{.id = "accept", .label = "Accept trade", .command_line = "trade.accept"},
                                          {.id = "decline", .label = "Decline trade", .command_line = "trade.decline"},
                                          {.id = "confirm", .label = "Confirm trade", .command_line = "trade.confirm"},
                                          {.id = "cancel", .label = "Cancel trade", .command_line = "trade.cancel"}},
                              .visible = false});
    api::register_text_fields(app, panel_id,
                              {{.id = "with",
                                .placeholder = "Trade with (name)",
                                .max_chars = 16,
                                .submit_command = "trade.request",
                                .clear_on_submit = true,
                                .empty_submit_line = std::nullopt}});
    api::register_hud_widget(app, {.id = std::string(trade_widget),
                                   .anchor = api::HudAnchor::BottomRight,
                                   .kind = api::HudKind::text(18.0F),
                                   .visible = false});
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("direct_trade.run_trades", &run_trades, {}, {},
                                                                {std::string(gameplay_api::gameplay_items_set)}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("direct_trade.play_sounds", &play_trade_sounds,
                                                                {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(api::Schedule::Update, api::system_desc("direct_trade.show_trade", &show_trade, {}, {},
                                                           {std::string(api::read_grid_views_set)}));
}

}  // namespace retreat::modules_direct_trade
