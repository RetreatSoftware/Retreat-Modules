// Installs the market (port of `lib.rs`'s plugin).
#include <array>
#include <optional>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_market {

namespace api = engine_api;

std::expected<void, gameplay_api::GameplayError> MarketConfig::validate() const {
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&purchase_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        return std::unexpected(gameplay_api::invalid_data("purchase_sound: " + valid.error().message));
    }
    return {};
}

void install_market(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<MarketConfig>().validate(); !valid) {
        throw api::FatalError("invalid MarketConfig: " + valid.error().message);
    }
    api::register_net_state<MarketPurchases>(world);
    world.init_resource<MarketClock>();
    world.init_resource<MarketListingPrice>();
    world.init_resource<RefreshTicks>();
    api::register_command(app, "market.open", "market.open", &open_command);
    api::register_command(app, "market.close", "market.close", &close_command);
    api::register_command(app, "market.price", "market.price <gold>", &price_command);
    api::register_command(app, "market.offer", "market.offer <uid> <x> <y> <0|1>", &offer_command);
    api::register_command(app, "market.list", "market.list <uid> <price>", &list_command);
    api::allow_client_command(app, "market.open");
    api::allow_client_command(app, "market.close");
    api::allow_client_command(app, "market.list");
    api::register_command(app, "assert.market_listings", "assert.market_listings <count>", &assert_listings_command);
    api::register_command(app, "assert.market_listed", "assert.market_listed <base> <gold>", &assert_listed_command);
    api::register_panel(app, {.id = std::string(panel_id),
                              .title = "Market",
                              .anchor = api::PanelAnchor::TopRight,
                              .direction = api::PanelDirection::Column,
                              .entries = {{.id = "open", .label = "Open the market", .command_line = "market.open"},
                                          {.id = "close", .label = "Close the market", .command_line = "market.close"}},
                              .visible = false});
    api::register_text_fields(app, panel_id,
                              {{.id = "price",
                                .placeholder = "Listing price (Enter)",
                                .max_chars = 9,
                                .submit_command = "market.price",
                                .clear_on_submit = false,
                                .empty_submit_line = std::nullopt}});
    const std::string items(gameplay_api::gameplay_items_set);
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("market.run_clock", &run_clock, {}, {}, {items}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("market.buy_taken_copies", &buy_taken_copies, {"market.run_clock"}, {}, {items}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("market.close_when_away", &close_when_away,
                                                                {"market.buy_taken_copies"}, {}, {items}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("market.refresh_windows", &refresh_windows,
                                                                {"market.close_when_away"}, {}, {items}));
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("market.play_purchase_sounds", &play_purchase_sounds,
                                                                {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(api::Schedule::Update, api::system_desc("market.show_panel", &show_panel_at_market));
}

}  // namespace retreat::modules_market
