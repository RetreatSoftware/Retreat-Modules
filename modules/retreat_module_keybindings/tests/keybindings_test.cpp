#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/input_actions.hpp"
#include "retreat_engine_api/ui_panel.hpp"
#include "retreat_engine_store/save_store.hpp"
#include "retreat_module_keybindings/module.hpp"

// Replaces the Rust tests of crates/retreat_module_keybindings (src/rules.rs and tests/): captured keys are fed to
// KeyCapture as the engine would.
namespace retreat::modules_keybindings {
namespace {

using engine_api::InputKey;

bool has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

engine_store::Json json(const char* text) {
    return engine_store::parse_json_text(text).value_or(engine_store::Json{});
}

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

    explicit Harness(engine_store::SaveStore store = engine_store::SaveStore::in_memory()) {
        world().insert_resource(std::move(store));
        engine_api::register_action(
            app, {.id = "forward", .command_line = std::string(engine_api::held_only), .default_keys = {InputKey::W}});
        engine_api::register_action(
            app, {.id = "loot", .command_line = std::string(engine_api::held_only), .default_keys = {InputKey::F}});
        engine_api::register_action(
            app, {.id = "portal", .command_line = std::string(engine_api::held_only), .default_keys = {InputKey::F}});
        engine_api::register_panel(
            app, {.id = "pause",
                  .title = std::nullopt,
                  .anchor = engine_api::PanelAnchor::Center,
                  .direction = engine_api::PanelDirection::Column,
                  .entries = {{.id = "log_out", .label = "Log out", .command_line = "keybindings.close"}},
                  .visible = true});
        KeybindingsConfig config;
        config.rows = {{.label = "Forward", .actions = {"forward"}},
                       {.label = "Interact", .actions = {"loot", "portal"}}};
        config.pause_panel = "pause";
        config.pause_before = "log_out";
        world().insert_resource(std::move(config));
        install_keybindings(app);
        EXPECT_TRUE(app.finish().has_value());
        app.run_schedule(engine_api::Schedule::Startup);
    }
    void press(InputKey key) {
        world().resource<engine_api::KeyCapture>().press(key);
        app.run_schedule(engine_api::Schedule::Update);
    }
    engine_api::UiPanels& panels() {
        return world().resource<engine_api::UiPanels>();
    }
    std::vector<std::string> entry_ids(std::string_view panel) {
        std::vector<std::string> ids;
        for (const auto& entry : panels().visible_entries(panel)) {
            ids.push_back(entry.id);
        }
        return ids;
    }
    std::vector<InputKey> keys(std::string_view action) {
        return world().resource<engine_api::InputActions>().keys(action);
    }
};

TEST(Keybindings, AFreeKeyReplacesTheRowsKeysOnly) {
    EXPECT_EQ(rebind({{InputKey::W}, {InputKey::S}}, 0, InputKey::Q), (KeyRows{{InputKey::Q}, {InputKey::S}}));
}

TEST(Keybindings, ATakenKeySwapsTheTwoRows) {
    const KeyRows rows{{InputKey::W}, {InputKey::S}, {InputKey::F}};
    EXPECT_EQ(rebind(rows, 0, InputKey::S), (KeyRows{{InputKey::S}, {InputKey::W}, {InputKey::F}}));
    EXPECT_EQ(rebind(rows, 0, InputKey::W), rows);
    const KeyRows two{{InputKey::MouseLeft}, {InputKey::Q, InputKey::W}};
    EXPECT_EQ(rebind(two, 0, InputKey::W), (KeyRows{{InputKey::W}, {InputKey::Q, InputKey::MouseLeft}}));
}

TEST(Keybindings, SavedDataRoundTripsAndBadDataSaysWhy) {
    const Bindings bindings{{"a", {InputKey::W, InputKey::Q}}, {"b", {}}};
    EXPECT_EQ(bindings_from_data(bindings_to_data(bindings)).value_or(Bindings{}), bindings);
    const auto unknown = bindings_from_data(json(R"({"a": ["Nope"]})"));
    ASSERT_FALSE(unknown.has_value());
    EXPECT_TRUE(has(unknown.error(), "Nope")) << unknown.error();
    EXPECT_FALSE(bindings_from_data(json("3")).has_value());
}

TEST(Keybindings, TheSettingsButtonOpensAWindowOverThePauseMenu) {
    Harness game;
    EXPECT_EQ(game.entry_ids("pause"), (std::vector<std::string>{"settings", "log_out"}));
    EXPECT_EQ(game.run("keybindings.open"), "");
    EXPECT_TRUE(game.panels().is_drawn("keybindings"));
    EXPECT_FALSE(game.panels().is_drawn("pause"));
    EXPECT_EQ(game.entry_ids("keybindings"), (std::vector<std::string>{"forward", "loot", "reset", "back"}));
    // The pause menu goes away (Escape, log out): the window goes with it.
    EXPECT_TRUE(game.panels().set_visible("pause", false).has_value());
    game.app.run_schedule(engine_api::Schedule::Update);
    EXPECT_FALSE(game.panels().is_visible("keybindings"));
    EXPECT_TRUE(has(game.run("keybindings.open"), "open it first"));
}

TEST(Keybindings, ACapturedKeyRebindsTheWholeRowSwapsAndIsSavedAndLoaded) {
    Harness game;
    EXPECT_EQ(game.run("keybindings.rebind portal"), "");
    game.press(InputKey::E);
    EXPECT_EQ(game.keys("loot"), std::vector<InputKey>{InputKey::E});
    EXPECT_EQ(game.keys("portal"), std::vector<InputKey>{InputKey::E});
    EXPECT_EQ(game.run("keybindings.rebind forward"), "");
    game.press(InputKey::E);
    EXPECT_EQ(game.run("assert.keybinding forward E"), "");
    EXPECT_EQ(game.run("assert.keybinding loot W"), "");
    EXPECT_EQ(game.run("assert.keybinding portal W"), "");

    // A "new run" with the document the first one saved.
    const auto saved = game.world()
                           .resource<engine_store::SaveStore>()
                           .load(keybindings_module_id)
                           .value_or(std::nullopt)
                           .value_or(engine_store::SavedData{});
    auto store = engine_store::SaveStore::in_memory();
    ASSERT_TRUE(store.save(keybindings_module_id, saved.version, saved.data).has_value());
    Harness next(std::move(store));
    EXPECT_EQ(next.run("assert.keybinding forward E"), "");
    EXPECT_EQ(next.run("assert.keybinding portal W"), "");
    EXPECT_EQ(next.run("keybindings.reset"), "");
    EXPECT_EQ(next.run("assert.keybinding forward W"), "");
    EXPECT_EQ(next.run("assert.keybinding portal F"), "");
}

TEST(Keybindings, EscapeCancelsAndAnUnknownRowIsRefused) {
    Harness game;
    EXPECT_EQ(game.run("keybindings.rebind forward"), "");
    game.press(InputKey::Escape);
    EXPECT_EQ(game.run("assert.keybinding forward W"), "");
    const std::string error = game.run("keybindings.rebind jump");
    EXPECT_TRUE(has(error, "rows: forward, loot")) << error;
}

TEST(Keybindings, AGameWithoutRowsCannotInstall) {
    engine_api::App app;
    EXPECT_THROW(install_keybindings(app), std::invalid_argument);
}

}  // namespace
}  // namespace retreat::modules_keybindings
