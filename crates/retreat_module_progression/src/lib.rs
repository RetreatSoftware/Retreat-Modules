//! Progression (crawler plan phase 3): experience, levels, stats and classes.
//!
//! Decided with the user: killing monsters and opening chests give experience; every level gives
//! small stat gains automatically (players never assign points); an **Adventurer** phase (no
//! class) lasts until level [`ClassCatalog::choose_at_level`] (10), where the player chooses a
//! class and gets its first ability; more abilities come at 15, 20 and 25; 30 and 60 exist as
//! data, switched off. Level, experience and class survive death (they are saved).
//!
//! Where the game is decided, every tick:
//! 1. A playing character's body gets its saved `CharacterProgress` (record part `progression` of
//!    `character/<id>`: level, experience, class; level 1 for a new one).
//! 2. Every `XpAwarded` of the tick (`GameplaySystems::Progress`) adds experience; each time it
//!    reaches the next level's need (the pure [`gain_xp`], [`XpCurve`]) the level rises, up to
//!    [`ProgressionConfig::max_level`]. A change is saved at once.
//! 3. Stats: the contract's pure `derive_stats` from the level, the class's gains, the equipped
//!    items' stat affixes (`gear_stats`) and the body's `ActiveBuffs`, with
//!    [`ProgressionConfig::stat_rules`]; written as `CharacterStats` (pools, power). Also the
//!    contract's `CharacterLevel` (equipment's level requirement) and `KnownAbilities` (the class's
//!    enabled abilities up to the level, `unlocked_abilities`).
//!
//! **Sound** (crawler phase 6): [`ProgressionConfig::level_up_sound`] (default `None`: silent),
//! heard by the player who rose, the same everywhere, from the synced level (`sounds.rs`).
//!
//! Clients only show: everything above is shared state. A "Choose your class" panel (one button
//! per class of the data) shows while this machine's character may choose.
//!
//! Commands (player requests, routed to the server): `progression.choose_class <class>` (at the
//! choosing level, once), `progression.test_xp <amount>` (clients may send it only with
//! [`ProgressionConfig::test_commands`], which also shows a test panel). Assertions:
//! `assert.progress <entity> <level> <xp>`, `assert.class <entity> <class|none>`,
//! `assert.stats <entity> <str> <agi> <int> <vit>`, `assert.knows <entity> <ability>`.
//! Readouts: `hud_3_progress` ("Level 3 Adventurer   XP 40 / 120") and `hud_4_stats`.

mod commands;
mod sounds;
mod systems;
mod ui;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppNetExt, AppUiExt, HudAnchor, HudKind, HudWidget, PanelAnchor,
    PanelDirection, UiPanel,
};
use retreat_gameplay_api::{
    CharacterProgress, ClassCatalog, GameplaySystems, SoundCue, StatRules, Stats,
    add_gameplay_contract, validate_cues,
};

pub use ui::{PROGRESS_WIDGET, STATS_WIDGET};

/// This module's record part (and id).
pub const PROGRESS_RECORD_PART: &str = "progression";
/// The data version of the record.
pub const PROGRESS_RECORD_VERSION: u32 = 1;

/// Experience a level needs: `first` for level 1 to 2, `per_level` more for each level after.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct XpCurve {
    pub first: u32,
    pub per_level: u32,
}

impl XpCurve {
    /// Experience from `level` to the next.
    pub fn needed(&self, level: u32) -> u32 {
        self.first + self.per_level * level.saturating_sub(1)
    }
}

/// Adds `amount` experience: levels rise while the experience reaches the need, up to
/// `max_level` (where experience stops counting). Returns how many levels were gained (pure).
pub fn gain_xp(
    progress: &mut CharacterProgress,
    amount: u32,
    curve: XpCurve,
    max_level: u32,
) -> u32 {
    let mut gained = 0;
    progress.level = progress.level.clamp(1, max_level.max(1));
    if progress.level < max_level {
        progress.xp = progress.xp.saturating_add(amount);
    }
    while progress.level < max_level && progress.xp >= curve.needed(progress.level) {
        progress.xp -= curve.needed(progress.level);
        progress.level += 1;
        gained += 1;
    }
    if progress.level >= max_level {
        progress.xp = 0;
    }
    progress.xp_to_next = if progress.level >= max_level {
        0
    } else {
        curve.needed(progress.level)
    };
    gained
}

/// Placeholder numbers and switches (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct ProgressionConfig {
    pub curve: XpCurve,
    pub max_level: u32,
    pub stat_rules: StatRules,
    /// The test experience from clients and its panel (off by default; a testbed turns it on).
    pub test_commands: bool,
    /// Whether the stats line (`STR 5  AGI 5 ...`, widget `hud_4_stats`) is drawn (a game that
    /// shows stats elsewhere, such as the equipment window, turns it off).
    pub show_stats_line: bool,
    /// How much the test button gives.
    pub test_xp: u32,
    /// A level up, heard by its player (`None`: silent).
    pub level_up_sound: Option<SoundCue>,
}

impl Default for ProgressionConfig {
    fn default() -> Self {
        Self {
            curve: XpCurve {
                first: 40,
                per_level: 20,
            },
            max_level: 60,
            stat_rules: StatRules {
                base: Stats::new(5, 5, 5, 5),
                per_level: Stats::new(1, 1, 1, 1),
                base_health: 60,
                health_per_vitality: 8,
                base_stamina: 60,
                stamina_per_agility: 4,
                base_mana: 20,
                mana_per_intelligence: 6,
                power_percent_per_point: 3,
            },
            test_commands: false,
            show_stats_line: true,
            test_xp: 250,
            level_up_sound: None,
        }
    }
}

const TEST_PANEL: &str = "progression_test";
const CLASS_PANEL: &str = "progression_class";

/// Adds progression. Insert a [`ProgressionConfig`] and the game's `ClassCatalog` first.
pub struct ProgressionModulePlugin;

impl Plugin for ProgressionModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<ProgressionConfig>();
        let config = app.world().resource::<ProgressionConfig>().clone();
        if config.max_level == 0 || config.curve.first == 0 {
            panic!("invalid ProgressionConfig: max_level and curve.first must be at least 1");
        }
        if let Err(problem) = validate_cues([&config.level_up_sound]) {
            panic!("invalid ProgressionConfig: level_up_sound: {problem}");
        }
        let classes = app.world().resource::<ClassCatalog>().clone();
        app.register_command(
            "progression.choose_class",
            "progression.choose_class <class>",
            commands::choose_class_command,
        )
        .register_command(
            "progression.test_xp",
            "progression.test_xp <amount>",
            commands::test_xp_command,
        )
        .register_command(
            "assert.progress",
            "assert.progress <entity> <level> <xp>",
            commands::assert_progress_command,
        )
        .register_command(
            "assert.class",
            "assert.class <entity> <class|none>",
            commands::assert_class_command,
        )
        .register_command(
            "assert.stats",
            "assert.stats <entity> <str> <agi> <int> <vit>",
            commands::assert_stats_command,
        )
        .register_command(
            "assert.knows",
            "assert.knows <entity> <ability>",
            commands::assert_knows_command,
        )
        .allow_client_command("progression.choose_class")
        .register_panel(UiPanel {
            id: TEST_PANEL,
            title: Some("Progression (test)"),
            anchor: PanelAnchor::TopLeft,
            direction: PanelDirection::Column,
            entries: ui::test_entries(config.test_xp),
            visible: false,
        })
        .register_panel(UiPanel {
            id: CLASS_PANEL,
            title: Some("Choose your class"),
            anchor: PanelAnchor::Center,
            direction: PanelDirection::Column,
            entries: ui::class_entries(&classes),
            visible: false,
        })
        .register_hud_widget(HudWidget {
            id: PROGRESS_WIDGET,
            anchor: HudAnchor::TopRight,
            kind: HudKind::Text { font_size: 20.0 },
            visible: false,
        })
        .register_hud_widget(HudWidget {
            id: STATS_WIDGET,
            anchor: HudAnchor::TopRight,
            kind: HudKind::Text { font_size: 18.0 },
            visible: false,
        })
        .add_systems(
            FixedUpdate,
            (
                systems::attach_progress,
                systems::award_xp,
                systems::derive_all,
                systems::save_changed,
            )
                .chain()
                .in_set(GameplaySystems::Progress),
        )
        .add_systems(
            FixedUpdate,
            sounds::play_level_sounds.after(GameplaySystems::Progress),
        )
        .add_systems(Update, (ui::show_readouts, ui::show_panels));
        if config.test_commands {
            app.allow_client_command("progression.test_xp");
        }
    }
}
