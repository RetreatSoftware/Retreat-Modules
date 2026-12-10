//! World loot (crawler plan phase 3; the orchestrator allowed items on the ground as world loot):
//! a player opens the contract `LootPile` in reach (a monster's drop, a dungeon chest; later a
//! corpse) and takes its items.
//!
//! - **Opening is a channel outside the safe areas** (the user's rule 2026-12-02, reference
//!   `World_Interactions_Reference.md`): `loot.open` (key `F` toggles with `loot.use`, silent with no
//!   pile in reach since F is every interaction module's key; or the "Loot"
//!   panel's button) starts the contract's `Channel` with a progress bar for
//!   [`WorldLootConfig::chest_seconds`] / `drop_seconds` / `corpse_seconds` (3 / 1.5 / 4 s,
//!   placeholders) and the window opens when it completes (`channel.rs`); moving, a hit, an attack,
//!   dying, pressing again or the pile going or being taken cancels it. Piles inside a safe area
//!   open at once. Opening (a player request routed to the server): the nearest pile whose reach covers the character's
//!   feet, not open for someone else. Its items (`LootPileContents`, server only) appear in the
//!   character's container `loot/<character>` (kind `Loot`, a grid of [`WorldLootConfig::columns`]
//!   with as many rows as they need), saved like every container (record part `world_loot` of the
//!   character, or the pile's own record when it has the contract's `LootPileRecord`: a corpse,
//!   crawler phase 4) in one atomic transaction; items get their unique ids then. The pile is marked
//!   open for the character (`LootPile::opened_by`) and `LootPileOpened` tells the pile's owner.
//! - **Taking** is the usual drag into the bag (`bag.put`, one atomic move of both containers);
//!   dropping onto the window (`loot.put`) puts an item back.
//! - While open, the pile's contents follow the window every tick. It closes on `loot.close`,
//!   when the character walks beyond [`WorldLootConfig::close_reach_factor`] times the reach, dies
//!   or stops playing, or when the pile goes; what is left stays in the pile.
//! - **Looks:** a chest is a box (lighter while it holds something), a drop a small glowing box.
//!
//! **Sound** (crawler phase 6): [`WorldLootConfig::take_sound`] (default `None`: silent), heard by
//! the player who takes an item out of a loot window, the same everywhere (`sounds.rs`).
//!
//! The module that makes a pile owns its life (a drop vanishes when empty, a chest refills).
//! Assertions: `assert.loot_open`, `assert.loot_closed` (this machine's player),
//! `assert.loot_piles <count>`, `assert.loot_items <pile> <count>`.

mod channel;
mod commands;
mod looks;
mod sounds;
mod sync;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppInputExt, AppNetExt, AppUiExt, InputAction, InputKey, PanelAnchor,
    PanelDirection, UiButtonEntry, UiPanel,
};
use retreat_gameplay_api::{GameplaySystems, SoundCue, add_gameplay_contract, validate_cues};

/// This module's record part (and id).
pub const LOOT_RECORD_PART: &str = "world_loot";

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct WorldLootConfig {
    pub columns: u32,
    /// The fewest rows a loot window has.
    pub min_rows: u32,
    /// An open pile closes when the character is farther than this many times its reach.
    pub close_reach_factor: f32,
    /// How long opening a chest is channeled outside the safe areas (the user's 3 s, placeholder;
    /// 0: at the press). Moving, being hit, attacking or pressing again cancels it.
    pub chest_seconds: f32,
    /// The same for a monster's drop (1.5 s).
    pub drop_seconds: f32,
    /// The same for a corpse (4 s).
    pub corpse_seconds: f32,
    /// How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    pub cancel_move_metres: f32,
    /// An item taken out of a loot window, heard by its taker (`None`: silent).
    pub take_sound: Option<SoundCue>,
}

impl Default for WorldLootConfig {
    fn default() -> Self {
        Self {
            columns: 6,
            min_rows: 4,
            close_reach_factor: 1.5,
            chest_seconds: 3.0,
            drop_seconds: 1.5,
            corpse_seconds: 4.0,
            cancel_move_metres: 0.3,
            take_sound: None,
        }
    }
}

const PANEL: &str = "world_loot";
const PANEL_ENTRIES: &[UiButtonEntry] = &[
    UiButtonEntry {
        id: "open",
        label: "Open [{key:loot_use}]",
        command_line: "loot.open",
    },
    UiButtonEntry {
        id: "close",
        label: "Close",
        command_line: "loot.close",
    },
];

/// Adds world loot.
pub struct WorldLootModulePlugin;

impl Plugin for WorldLootModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<WorldLootConfig>();
        if let Err(problem) = validate_cues([&app.world().resource::<WorldLootConfig>().take_sound])
        {
            panic!("invalid WorldLootConfig: take_sound: {problem}");
        }
        let config = app.world().resource::<WorldLootConfig>().clone();
        for (name, value) in [
            ("chest_seconds", config.chest_seconds),
            ("drop_seconds", config.drop_seconds),
            ("corpse_seconds", config.corpse_seconds),
            ("cancel_move_metres", config.cancel_move_metres),
        ] {
            if !(value.is_finite() && value >= 0.0) {
                panic!("invalid WorldLootConfig: {name} must be 0 or more, got {value}");
            }
        }
        app.init_resource::<channel::ChannelEvents>();
        app.register_command("loot.open", "loot.open", commands::open_command)
            .register_command("loot.close", "loot.close", commands::close_command)
            .register_command("loot.use", "loot.use", commands::use_command)
            .register_command(
                "loot.put",
                "loot.put <uid> <x> <y> <0|1>",
                commands::put_command,
            )
            .allow_client_command("loot.open")
            .allow_client_command("loot.close")
            .allow_client_command("loot.put")
            .register_command(
                "assert.loot_open",
                "assert.loot_open",
                commands::assert_open,
            )
            .register_command(
                "assert.loot_closed",
                "assert.loot_closed",
                commands::assert_closed,
            )
            .register_command(
                "assert.loot_piles",
                "assert.loot_piles <count>",
                commands::assert_piles,
            )
            .register_command(
                "assert.loot_items",
                "assert.loot_items <pile> <count>",
                commands::assert_items,
            )
            .register_action(InputAction {
                id: "loot_use",
                command_line: "loot.use",
                default_keys: &[InputKey::F],
            })
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Loot"),
                anchor: PanelAnchor::TopRight,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                (
                    sync::follow_open_piles.in_set(GameplaySystems::Drops),
                    sounds::play_take_sounds.after(GameplaySystems::Drops),
                    (channel::read_events, channel::run_channels)
                        .chain()
                        .in_set(GameplaySystems::Rewards),
                ),
            )
            .add_systems(Update, (looks::dress_piles, looks::show_panel));
    }
}
