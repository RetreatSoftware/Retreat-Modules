//! The module's behavior through its commands, without the engine: captured keys are fed to
//! `KeyCapture` as the engine would.

use bevy::prelude::*;
use retreat_engine_api::{
    AppInputExt, AppUiExt, CommandRegistry, HELD_ONLY, InputAction, InputActions, InputKey,
    KeyCapture, PanelAnchor, PanelDirection, SaveStore, UiButtonEntry, UiPanel, UiPanels,
    run_command_line,
};
use retreat_module_keybindings::{KeybindingRow, KeybindingsConfig, KeybindingsModulePlugin};

const PAUSE: &[UiButtonEntry] = &[UiButtonEntry {
    id: "log_out",
    label: "Log out",
    command_line: "keybindings.close",
}];

fn app(store: SaveStore) -> App {
    let mut app = App::new();
    app.init_resource::<CommandRegistry>()
        .insert_resource(store);
    for (id, key) in [
        ("forward", InputKey::W),
        ("loot", InputKey::F),
        ("portal", InputKey::F),
    ] {
        app.register_action(InputAction {
            id,
            command_line: HELD_ONLY,
            default_keys: match key {
                InputKey::W => &[InputKey::W],
                _ => &[InputKey::F],
            },
        });
    }
    app.register_panel(UiPanel {
        id: "pause",
        title: None,
        anchor: PanelAnchor::Center,
        direction: PanelDirection::Column,
        entries: PAUSE,
        visible: true,
    });
    app.insert_resource(KeybindingsConfig {
        rows: vec![
            KeybindingRow {
                label: "Forward",
                actions: vec!["forward"],
            },
            KeybindingRow {
                label: "Interact",
                actions: vec!["loot", "portal"],
            },
        ],
        pause_panel: Some("pause"),
        pause_before: Some("log_out"),
    })
    .add_plugins(KeybindingsModulePlugin);
    app.finish();
    app.update();
    app
}

fn run(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line).unwrap_or_else(|error| panic!("{line}: {error}"));
}

fn press(app: &mut App, key: InputKey) {
    app.world_mut().resource_mut::<KeyCapture>().press(key);
    app.update();
}

fn keys(app: &App, action: &str) -> Vec<InputKey> {
    app.world().resource::<InputActions>().keys(action)
}

#[test]
fn the_settings_button_opens_a_window_over_the_pause_menu() {
    let mut app = app(SaveStore::in_memory());
    let ids: Vec<&str> = app
        .world()
        .resource::<UiPanels>()
        .visible_entries("pause")
        .iter()
        .map(|entry| entry.id)
        .collect();
    assert_eq!(ids, ["settings", "log_out"]);
    run(&mut app, "keybindings.open");
    let panels = app.world().resource::<UiPanels>();
    assert!(panels.is_drawn("keybindings") && !panels.is_drawn("pause"));
    let rows: Vec<&str> = panels
        .visible_entries("keybindings")
        .iter()
        .map(|entry| entry.id)
        .collect();
    assert_eq!(rows, ["forward", "loot", "reset", "back"]);
    // The pause menu goes away (Escape, log out): the window goes with it.
    app.world_mut()
        .resource_mut::<UiPanels>()
        .set_visible("pause", false)
        .unwrap();
    app.update();
    assert!(!app.world().resource::<UiPanels>().is_visible("keybindings"));
}

#[test]
fn a_captured_key_rebinds_the_whole_row_swaps_and_is_saved_and_loaded() {
    let mut app = app(SaveStore::in_memory());
    run(&mut app, "keybindings.rebind portal");
    press(&mut app, InputKey::E);
    assert_eq!(keys(&app, "loot"), vec![InputKey::E]);
    assert_eq!(keys(&app, "portal"), vec![InputKey::E]);
    run(&mut app, "keybindings.rebind forward");
    press(&mut app, InputKey::E);
    run(&mut app, "assert.keybinding forward E");
    run(&mut app, "assert.keybinding loot W");
    run(&mut app, "assert.keybinding portal W");

    let store = app.world_mut().remove_resource::<SaveStore>().unwrap();
    let mut next = self::app(store);
    run(&mut next, "assert.keybinding forward E");
    run(&mut next, "assert.keybinding portal W");
    run(&mut next, "keybindings.reset");
    run(&mut next, "assert.keybinding forward W");
    run(&mut next, "assert.keybinding portal F");
}

#[test]
fn escape_cancels_and_an_unknown_row_is_refused() {
    let mut app = app(SaveStore::in_memory());
    run(&mut app, "keybindings.rebind forward");
    press(&mut app, InputKey::Escape);
    run(&mut app, "assert.keybinding forward W");
    let error = run_command_line(app.world_mut(), "keybindings.rebind jump")
        .unwrap_err()
        .to_string();
    assert!(error.contains("rows: forward, loot"), "{error}");
}
