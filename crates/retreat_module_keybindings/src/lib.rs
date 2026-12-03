//! Key bindings: the "Controls" window of the pause menu. One button per row of
//! [`KeybindingsConfig::rows`] shows the row's keys; pressing it makes the next key or mouse button
//! the row's key (Escape cancels; a key another row has is swapped, [`rebind`]). "Reset to
//! defaults" restores the keys the modules declared.
//!
//! **Which actions are offered is the game's choice** (debug and menu actions stay out). A row may
//! hold several actions that always share their keys (one interact key for loot and portals).
//!
//! **Pause menu.** With [`KeybindingsConfig::pause_panel`] set, this module adds a "Settings"
//! button to that panel (another module's) and covers it while the window is open; if the pause
//! menu goes away (Escape, log out) the window closes with it.
//!
//! **Saved** on this machine (`SaveStore`, module id `keybindings`), loaded at startup. Bindings
//! are local input: nothing is sent to a server.

mod rules;

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppUiExt, CommandArgs, CommandOutcome, CommandResult, InputActions, InputKey,
    KeyCapture, PanelAnchor, PanelDirection, SaveStore, UiButtonEntry, UiPanel, UiPanels,
};

pub use rules::{bindings_from_data, bindings_to_data, rebind};

/// The window's panel id.
pub const KEYBINDINGS_PANEL: &str = "keybindings";
/// The id this module saves under.
pub const MODULE_ID: &str = "keybindings";
/// The data version this module writes and the newest it can read.
pub const DATA_VERSION: u32 = 1;

/// One line of the window.
#[derive(Debug, Clone)]
pub struct KeybindingRow {
    /// What the player reads (`Move forward`).
    pub label: &'static str,
    /// The input actions this line rebinds together (at least one); the first names the line's
    /// button and shows its keys.
    pub actions: Vec<&'static str>,
}

/// What the game offers for rebinding. Insert it before the plugin.
#[derive(Resource, Debug, Clone, Default)]
pub struct KeybindingsConfig {
    pub rows: Vec<KeybindingRow>,
    /// The pause menu to put the "Settings" button in, if the game has one.
    pub pause_panel: Option<&'static str>,
    /// The entry of `pause_panel` the button goes before (at the end if `None`).
    pub pause_before: Option<&'static str>,
}

/// Adds the Controls window and the `keybindings.*` commands.
pub struct KeybindingsModulePlugin;

impl Plugin for KeybindingsModulePlugin {
    fn build(&self, app: &mut App) {
        let rows = app
            .world()
            .get_resource::<KeybindingsConfig>()
            .map(|config| config.rows.clone())
            .unwrap_or_default();
        assert!(
            !rows.is_empty() && rows.iter().all(|row| !row.actions.is_empty()),
            "keybindings: insert a KeybindingsConfig with at least one row, each with at least one \
             action, before adding KeybindingsModulePlugin"
        );
        app.register_panel(UiPanel {
            id: KEYBINDINGS_PANEL,
            title: Some("Controls"),
            anchor: PanelAnchor::Center,
            direction: PanelDirection::Column,
            entries: window_entries(&rows),
            visible: false,
        })
        .init_resource::<KeyCapture>()
        .register_command("keybindings.open", "keybindings.open", open_command)
        .register_command("keybindings.close", "keybindings.close", close_command)
        .register_command(
            "keybindings.rebind",
            "keybindings.rebind <action>",
            rebind_command,
        )
        .register_command("keybindings.reset", "keybindings.reset", reset_command)
        .register_command(
            "assert.keybinding",
            "assert.keybinding <action> <key|unbound>",
            assert_command,
        )
        .add_systems(Startup, load_bindings)
        .add_systems(Update, (apply_captured_key, close_with_pause_menu));
    }

    /// Every other plugin has registered its actions and panels by now.
    fn finish(&self, app: &mut App) {
        let config = app.world().resource::<KeybindingsConfig>().clone();
        let actions = app.world().resource::<InputActions>();
        for row in &config.rows {
            for action in &row.actions {
                assert!(
                    actions.contains(action),
                    "keybindings: row `{}` names the action `{action}`, which no plugin \
                     registered; actions: {}",
                    row.label,
                    actions.ids().join(", ")
                );
            }
        }
        if let Some(panel) = config.pause_panel {
            let settings = UiButtonEntry {
                id: "settings",
                label: "Settings",
                command_line: "keybindings.open",
            };
            app.world_mut()
                .resource_mut::<UiPanels>()
                .insert_entry(panel, config.pause_before, settings)
                .unwrap_or_else(|why| panic!("keybindings: no Settings button: {why}"));
        }
    }
}

/// One button per row, then Reset and Back. Entry texts are `&'static`: made once per app.
fn window_entries(rows: &[KeybindingRow]) -> &'static [UiButtonEntry] {
    let leak = |text: String| -> &'static str { Box::leak(text.into_boxed_str()) };
    let mut entries: Vec<UiButtonEntry> = rows
        .iter()
        .map(|row| {
            let first = row.actions[0];
            UiButtonEntry {
                id: first,
                label: leak(format!("{}: {{key:{first}}}", row.label)),
                command_line: leak(format!("keybindings.rebind {first}")),
            }
        })
        .collect();
    entries.push(UiButtonEntry {
        id: "reset",
        label: "Reset to defaults",
        command_line: "keybindings.reset",
    });
    entries.push(UiButtonEntry {
        id: "back",
        label: "Back",
        command_line: "keybindings.close",
    });
    Box::leak(entries.into_boxed_slice())
}

fn set_open(world: &mut World, open: bool) -> Result<(), String> {
    let pause_panel = world.resource::<KeybindingsConfig>().pause_panel;
    if !open {
        world.resource_mut::<KeyCapture>().cancel();
    }
    let mut panels = world.resource_mut::<UiPanels>();
    panels.set_visible(KEYBINDINGS_PANEL, open)?;
    if let Some(panel) = pause_panel {
        panels.set_covered(panel, open)?;
    }
    Ok(())
}

/// `keybindings.open`: only over an open pause menu when the game has one.
fn open_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if let Some(panel) = world.resource::<KeybindingsConfig>().pause_panel
        && !world.resource::<UiPanels>().is_visible(panel)
    {
        return Err(args.failure(format!(
            "the pause menu (panel `{panel}`) is not open; open it first"
        )));
    }
    set_open(world, true).map_err(|why| args.failure(why))?;
    Ok(CommandOutcome::Continue)
}

/// `keybindings.close`: back to the pause menu.
fn close_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    set_open(world, false).map_err(|why| args.failure(why))?;
    Ok(CommandOutcome::Continue)
}

/// The window never outlives the pause menu under it.
fn close_with_pause_menu(world: &mut World) {
    let Some(panel) = world.resource::<KeybindingsConfig>().pause_panel else {
        return;
    };
    let panels = world.resource::<UiPanels>();
    if panels.is_visible(KEYBINDINGS_PANEL) && !panels.is_visible(panel) {
        // Both panels are registered, so this cannot fail.
        let _ = set_open(world, false);
    }
}

/// `keybindings.rebind <action>`: the next key or mouse button becomes the key of the row that
/// holds `action`.
fn rebind_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let action: String = args.parse(0, "action")?;
    let config = world.resource::<KeybindingsConfig>();
    let Some(row) = row_of(config, &action) else {
        let offered: Vec<&str> = config.rows.iter().map(|row| row.actions[0]).collect();
        return Err(args.failure(format!(
            "no row holds the action `{action}`; rows: {}",
            offered.join(", ")
        )));
    };
    let first = config.rows[row].actions[0];
    world.resource_mut::<KeyCapture>().start(first);
    Ok(CommandOutcome::Continue)
}

fn row_of(config: &KeybindingsConfig, action: &str) -> Option<usize> {
    config
        .rows
        .iter()
        .position(|row| row.actions.contains(&action))
}

/// Gives the captured key to its row (and swaps the row that had it), then saves.
fn apply_captured_key(world: &mut World) {
    if !world.resource::<KeyCapture>().has_result() {
        return;
    }
    let Some((action, key)) = world.resource_mut::<KeyCapture>().take_result() else {
        return;
    };
    let config = world.resource::<KeybindingsConfig>().clone();
    // A capture another feature started is not ours (we start only offered actions).
    let Some(changed) = row_of(&config, &action) else {
        return;
    };
    let mut actions = world.resource_mut::<InputActions>();
    let before: Vec<Vec<InputKey>> = config
        .rows
        .iter()
        .map(|row| actions.keys(row.actions[0]))
        .collect();
    for (row, keys) in config.rows.iter().zip(rebind(&before, changed, key)) {
        for action in &row.actions {
            // Checked in `finish`: every row action exists.
            let _ = actions.set_keys(action, &keys);
        }
    }
    save_bindings(world);
}

fn offered_actions(world: &World) -> Vec<&'static str> {
    let config = world.resource::<KeybindingsConfig>();
    config
        .rows
        .iter()
        .flat_map(|row| row.actions.iter().copied())
        .collect()
}

fn save_bindings(world: &mut World) {
    let actions = world.resource::<InputActions>();
    let bindings: BTreeMap<String, Vec<InputKey>> = offered_actions(world)
        .into_iter()
        .map(|action| (action.to_string(), actions.keys(action)))
        .collect();
    let Some(mut store) = world.get_resource_mut::<SaveStore>() else {
        return;
    };
    if let Err(error) = store.save(MODULE_ID, DATA_VERSION, &bindings_to_data(&bindings)) {
        warn!("keybindings: the new keys apply but were not saved: {error}");
    }
}

/// Applies the saved keys over the defaults. A damaged save is reported and ignored; saved
/// actions the game no longer offers are skipped.
fn load_bindings(world: &mut World) {
    let Some(store) = world.get_resource::<SaveStore>() else {
        return;
    };
    let loaded = store
        .load(MODULE_ID)
        .and_then(|saved| match saved {
            Some(saved) => {
                saved.check_not_newer_than(MODULE_ID, DATA_VERSION)?;
                Ok(Some(saved))
            }
            None => Ok(None),
        })
        .map_err(|error| error.to_string())
        .and_then(|saved| {
            saved
                .map(|saved| bindings_from_data(&saved.data))
                .transpose()
        });
    let bindings = match loaded {
        Ok(Some(bindings)) => bindings,
        Ok(None) => return,
        Err(why) => {
            warn!(
                "keybindings: saved keys ignored, defaults apply: {why} (`save.delete {MODULE_ID}`)"
            );
            return;
        }
    };
    let offered = offered_actions(world);
    let mut actions = world.resource_mut::<InputActions>();
    for action in offered {
        if let Some(keys) = bindings.get(action) {
            let _ = actions.set_keys(action, keys);
        }
    }
}

/// `keybindings.reset`: the keys the modules declared, for every offered action.
fn reset_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    world.resource_mut::<KeyCapture>().cancel();
    let offered = offered_actions(world);
    let mut actions = world.resource_mut::<InputActions>();
    for action in offered {
        let keys = actions.default_keys(action);
        let _ = actions.set_keys(action, keys);
    }
    save_bindings(world);
    Ok(CommandOutcome::Continue)
}

/// `assert.keybinding <action> <key|unbound>`: the action has exactly that key.
fn assert_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let action: String = args.parse(0, "action")?;
    let wanted: String = args.parse(1, "key")?;
    let expected = if wanted == "unbound" {
        Vec::new()
    } else {
        vec![InputKey::parse(&wanted).map_err(|why| args.failure(why))?]
    };
    let actions = world.resource::<InputActions>();
    if !actions.contains(&action) {
        return Err(args.failure(format!("no action `{action}`")));
    }
    if actions.keys(&action) != expected {
        return Err(args.failure(format!(
            "action `{action}` has keys {}, expected {wanted}",
            actions.key_names(&action)
        )));
    }
    Ok(CommandOutcome::Continue)
}
