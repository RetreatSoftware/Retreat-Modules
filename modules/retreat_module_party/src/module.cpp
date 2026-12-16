#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/schedule.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_party {

void install_party(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<PartyConfig>();
    world.init_resource<PartyBook>();
    world.init_resource<detail::PanelWanted>();
    world.init_resource<detail::NoticeShown>();
    engine_api::register_net_state<PartyView>(world);
    engine_api::register_command(app, "party.invite", "party.invite <name>", &detail::invite_command);
    engine_api::register_command(app, "party.accept", "party.accept", &detail::accept_command);
    engine_api::register_command(app, "party.decline", "party.decline", &detail::decline_command);
    engine_api::register_command(app, "party.leave", "party.leave", &detail::leave_command);
    engine_api::register_command(app, "party.kick", "party.kick <name>", &detail::kick_command);
    for (const char* id : {"party.invite", "party.accept", "party.decline", "party.leave", "party.kick"}) {
        engine_api::allow_client_command(app, id);
    }
    engine_api::register_command(app, "party.toggle", "party.toggle", &detail::toggle_command);
    engine_api::register_command(app, "assert.party_members", "assert.party_members <names...|nobody>",
                                 &detail::assert_members_command);
    engine_api::register_command(app, "assert.party_invited", "assert.party_invited <name|nobody>",
                                 &detail::assert_invited_command);
    engine_api::register_command(app, "assert.party_notice", "assert.party_notice <text...>",
                                 &detail::assert_notice_command);
    engine_api::register_action(
        app, {.id = "party_toggle", .command_line = "party.toggle", .default_keys = {engine_api::InputKey::G}});
    engine_api::register_panel(
        app, {.id = detail::panel,
              .title = "Party ({key:party_toggle})",
              .anchor = engine_api::PanelAnchor::TopRight,
              .direction = engine_api::PanelDirection::Column,
              .entries = {{.id = "accept", .label = "Accept invitation", .command_line = "party.accept"},
                          {.id = "decline", .label = "Decline invitation", .command_line = "party.decline"},
                          {.id = "leave", .label = "Leave the party", .command_line = "party.leave"}},
              .visible = false});
    engine_api::register_text_fields(app, detail::panel,
                                     {{.id = "invite",
                                       .placeholder = "Invite (name)",
                                       .max_chars = 16,
                                       .submit_command = "party.invite",
                                       .clear_on_submit = true,
                                       .empty_submit_line = std::nullopt},
                                      {.id = "kick",
                                       .placeholder = "Remove (name)",
                                       .max_chars = 16,
                                       .submit_command = "party.kick",
                                       .clear_on_submit = true,
                                       .empty_submit_line = std::nullopt}});
    engine_api::register_hud_widget(app, {.id = party_widget,
                                          .anchor = engine_api::HudAnchor::BottomRight,
                                          .kind = engine_api::HudKind::text(18.0F),
                                          .visible = false});
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("party.keep_parties", &detail::keep_parties, {}, {},
                                           {std::string(gameplay_api::gameplay_act_set)}));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("party.show_party", &detail::show_party, {}, {},
                                           {std::string(engine_api::read_grid_views_set)}));
}

}  // namespace retreat::modules_party
