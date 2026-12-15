#include "retreat_module_menu/module.hpp"

#include <expected>
#include <string>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/ui_panel.hpp"

namespace retreat::modules_menu {

namespace {

engine_api::CommandResult toggle_command(engine_api::World& world, const engine_api::CommandArgs& args) {
    if (const auto expected = args.expect_count(0); !expected) {
        return std::unexpected(expected.error());
    }
    auto& panels = world.resource<engine_api::UiPanels>();
    if (const auto set = panels.set_visible(menu_panel_id, !panels.is_visible(menu_panel_id)); !set) {
        return std::unexpected(args.failure(set.error()));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

void install_menu(engine_api::App& app) {
    engine_api::register_panel(app,
                               {.id = std::string(menu_panel_id),
                                .title = "Paused",
                                .anchor = engine_api::PanelAnchor::Center,
                                .direction = engine_api::PanelDirection::Column,
                                .entries = {{.id = "resume", .label = "Resume", .command_line = "menu.toggle"},
                                            {.id = "reset", .label = "Reset boxes", .command_line = "physics.reset"},
                                            {.id = "quit", .label = "Quit", .command_line = "quit"}},
                                .visible = false});
    engine_api::register_command(app, "menu.toggle", "menu.toggle", &toggle_command);
    engine_api::register_action(
        app, {.id = "menu_toggle", .command_line = "menu.toggle", .default_keys = {engine_api::InputKey::Escape}});
}

}  // namespace retreat::modules_menu
