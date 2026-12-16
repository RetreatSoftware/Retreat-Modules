#include <array>
#include <format>
#include <string>
#include <vector>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_npc_vendor {

namespace api = engine_api;

std::expected<void, gameplay_api::GameplayError> NpcVendorConfig::validate() const {
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues{&purchase_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        return std::unexpected(gameplay_api::invalid_data("purchase_sound: " + valid.error().message));
    }
    return {};
}

void install_npc_vendor(api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    api::World& world = app.world();
    if (const auto valid = world.init_resource<NpcVendorConfig>().validate(); !valid) {
        throw api::FatalError("invalid NpcVendorConfig: " + valid.error().message);
    }
    api::register_net_state<VendorPurchases>(world);
    api::register_command(app, "vendor.open", "vendor.open", &open_command);
    api::register_command(app, "vendor.close", "vendor.close", &close_command);
    api::register_command(app, "vendor.sell", "vendor.sell <uid> <x> <y> <0|1>", &sell_command);
    api::allow_client_command(app, "vendor.open");
    api::allow_client_command(app, "vendor.close");
    api::allow_client_command(app, "vendor.sell");
    api::register_command(app, "assert.vendor_open", "assert.vendor_open", &assert_open_command);
    api::register_command(app, "assert.vendor_closed", "assert.vendor_closed", &assert_closed_command);
    api::register_command(app, "assert.vendor_price", "assert.vendor_price <base> <gold>", &assert_price_command);
    api::register_panel(app, {.id = std::string(panel_id),
                              .title = "Vendor",
                              .anchor = api::PanelAnchor::TopRight,
                              .direction = api::PanelDirection::Column,
                              .entries = {{.id = "open", .label = "Open the shop", .command_line = "vendor.open"},
                                          {.id = "close", .label = "Close the shop", .command_line = "vendor.close"}},
                              .visible = false});
    app.add_system(api::Schedule::FixedUpdate, api::system_desc("npc_vendor.buy_taken_copies", &buy_taken_copies, {},
                                                                {}, {std::string(gameplay_api::gameplay_items_set)}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("npc_vendor.close_when_away", &close_when_away, {"npc_vendor.buy_taken_copies"}, {},
                                    {std::string(gameplay_api::gameplay_items_set)}));
    app.add_system(api::Schedule::FixedUpdate,
                   api::system_desc("npc_vendor.play_purchase_sounds", &play_purchase_sounds,
                                    {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(api::Schedule::Update, api::system_desc("npc_vendor.show_panel", &show_panel_at_vendor));
}

}  // namespace retreat::modules_npc_vendor
