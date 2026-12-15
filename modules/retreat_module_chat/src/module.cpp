#include <array>
#include <string>

#include "internal.hpp"
#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/error.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_engine_api/net_state.hpp"
#include "retreat_engine_api/schedule.hpp"
#include "retreat_engine_api/ui_grid.hpp"
#include "retreat_engine_api/ui_hud.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_chat {

void install_chat(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::World& world = app.world();
    world.init_resource<ChatConfig>();
    const std::array<const std::optional<gameplay_api::SoundCue>*, 1> cues = {&world.resource<ChatConfig>().line_sound};
    if (const auto valid = gameplay_api::validate_cues(cues); !valid) {
        throw engine_api::FatalError("invalid ChatConfig: line_sound: " + valid.error().message);
    }
    world.init_resource<detail::ChatRates>();
    world.init_resource<detail::ChatHeard>();
    engine_api::register_net_state<ChatLog>(world);
    engine_api::register_command(app, "chat.say", "chat.say <text...>", &detail::say_command);
    engine_api::register_command(app, "chat.world", "chat.world <text...>", &detail::world_command);
    engine_api::register_command(app, "chat.local", "chat.local <text...>", &detail::local_command);
    engine_api::register_command(app, "chat.party", "chat.party <text...>", &detail::party_command);
    engine_api::register_command(app, "chat.whisper", "chat.whisper <name> <text...>", &detail::whisper_command);
    for (const char* id : {"chat.say", "chat.world", "chat.local", "chat.party", "chat.whisper"}) {
        engine_api::allow_client_command(app, id);
    }
    engine_api::register_command(app, "assert.chat_line", "assert.chat_line <text...>", &detail::assert_line_command);
    engine_api::register_command(app, "assert.chat_no_line", "assert.chat_no_line <text...>",
                                 &detail::assert_no_line_command);
    engine_api::register_action(app, {.id = "chat_focus",
                                      .command_line = "ui.focus_field chat message",
                                      .default_keys = {engine_api::InputKey::Enter}});
    engine_api::register_panel(app, {.id = detail::panel,
                                     .title = std::nullopt,
                                     .anchor = engine_api::PanelAnchor::BottomLeft,
                                     .direction = engine_api::PanelDirection::Column,
                                     .entries = {},
                                     .visible = false});
    engine_api::register_text_fields(app, detail::panel,
                                     {{.id = "message",
                                       .placeholder = "Chat  /p /l /w name",
                                       .max_chars = chat_field_chars,
                                       .submit_command = "chat.say",
                                       .clear_on_submit = true,
                                       .empty_submit_line = std::nullopt}});
    const ChatConfig config = world.resource<ChatConfig>();
    for (std::size_t n = 1; n <= config.shown_rows; ++n) {
        engine_api::register_hud_widget(app, {.id = chat_row_widget(n),
                                              .anchor = engine_api::HudAnchor::BottomLeft,
                                              .kind = engine_api::HudKind::text(config.font_size),
                                              .visible = false});
    }
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("chat.keep_logs", &detail::keep_logs, {}, {},
                                           {std::string(gameplay_api::gameplay_act_set)}));
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("chat.play_sounds", &detail::play_chat_sounds,
                                           {std::string(gameplay_api::gameplay_respawned_set)}));
    app.add_system(engine_api::Schedule::Update,
                   engine_api::system_desc("chat.show_chat", &detail::show_chat, {}, {},
                                           {std::string(engine_api::read_grid_views_set)}));
}

}  // namespace retreat::modules_chat
