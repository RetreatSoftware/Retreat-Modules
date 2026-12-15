#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_module_menu/module.hpp"

// Replaces the Rust tests of crates/retreat_module_menu/tests: the panel and its buttons (ids, resume closes the
// menu), toggling, the Escape binding and the usage error.
namespace retreat::modules_menu {
namespace {

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    Harness() {
        install_menu(app);
    }
};

TEST(Menu, ThePanelIsAHiddenCenteredColumnWithATitle) {
    Harness game;
    const auto& panels = game.world().resource<engine_api::UiPanels>();
    const engine_api::UiPanel* panel = panels.panel(menu_panel_id);
    ASSERT_NE(panel, nullptr);
    EXPECT_EQ(panel->anchor, engine_api::PanelAnchor::Center);
    EXPECT_EQ(panel->direction, engine_api::PanelDirection::Column);
    EXPECT_EQ(panel->title.value_or(""), "Paused");
    EXPECT_FALSE(panels.is_visible(menu_panel_id)) << "hidden at the start";
    ASSERT_EQ(panel->entries.size(), 3U);
    EXPECT_EQ(panel->entries[0].id, "resume");
    EXPECT_EQ(panel->entries[0].command_line, "menu.toggle");
    EXPECT_EQ(panel->entries[1].id, "reset");
    EXPECT_EQ(panel->entries[2].id, "quit");
}

TEST(Menu, ToggleShowsThenHidesThePanel) {
    Harness game;
    const auto& panels = game.world().resource<engine_api::UiPanels>();
    EXPECT_EQ(game.run("menu.toggle"), "");
    EXPECT_TRUE(panels.is_visible(menu_panel_id));
    EXPECT_EQ(game.run("menu.toggle"), "");
    EXPECT_FALSE(panels.is_visible(menu_panel_id));
}

TEST(Menu, EscapeRunsTheToggleCommand) {
    Harness game;
    const auto& actions = game.world().resource<engine_api::InputActions>();
    EXPECT_EQ(actions.keys("menu_toggle"), std::vector<engine_api::InputKey>{engine_api::InputKey::Escape});
    EXPECT_EQ(actions.command_line("menu_toggle").value_or(""), "menu.toggle");
}

TEST(Menu, ToggleWithAnArgumentShowsTheUsage) {
    Harness game;
    EXPECT_NE(game.run("menu.toggle now").find("usage: menu.toggle"), std::string::npos);
}

}  // namespace
}  // namespace retreat::modules_menu
