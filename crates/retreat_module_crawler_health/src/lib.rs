//! Crawler health (crawler plan phase 3): hit points for players and monsters, decided where the
//! game is decided.
//!
//! **A new module, not an extension of `health`** (decided 2026-11-28 under the rule "a mechanics
//! change is a new module"): the arena's `health` keys everything by `PlayerId`, runs respawn
//! timers and match rules; the crawler hurts entities (monsters are not players), follows area
//! rules and has no respawn timer. It declares `conflicts = ["health"]`.
//!
//! Rules:
//! - Every playing character's body (`PlayingCharacter` + `PlayerId`) gets the contract's `Health`
//!   (maximum from its `CharacterStats`, else [`CrawlerHealthConfig::base_max_health`]) and
//!   `CombatFaction::Player`. A new maximum keeps the missing hit points (`Health::set_max`).
//!   Monsters get theirs from the `monsters` module; any entity with `Health` and a
//!   `CombatFaction` can be hit.
//! - Every `HitRequested` (in `GameplaySystems::Damage`, in the order written) is checked again:
//!   the target must be alive and the attacker allowed (`can_harm`: no harm in a safe area, players
//!   hurt players only where PvP is on, monsters never hurt monsters). A raised `Guard` facing the
//!   attack blocks it when the target has the guard's stamina cost (it is spent); a blocked hit
//!   takes nothing. `HitApplied` reports each judged hit.
//! - The last hit point writes `CombatantDied` (once) and makes a dead player `Intangible`. There is
//!   **no respawn timer**: what happens to the dead is other modules' (monsters remove theirs; the
//!   crawler's `death_return` sends a player home and writes the contract's `ReviveRequested`, on
//!   which this module gives full health back and removes `Intangible`, in
//!   `GameplaySystems::Respawned`). A test button heals and revives too.
//! - **Arrival protection** (crawler phase 4): no hit lands on a body with the contract's
//!   `Protection` (given and ended by the entry portals).
//! - **Recovery** (decided with the user 2026-11-28): a player gets back only
//!   [`CrawlerHealthConfig::recovery_percent`] of what it lost, very slowly
//!   ([`CrawlerHealthConfig::recovery_per_second`]), then it stops ([`HealthRecovery`], shared so
//!   every machine recovers the same); the rest needs healing (abilities, later consumables).
//! - **Hit stun** (the user's rule, 2026-12-09): a hit that takes hit points from a player without
//!   killing it gives the contract's `HitStun` for [`CrawlerHealthConfig::hit_stun_seconds`] (the
//!   game's hit reaction clip length; 0, the default: none). It is counted down on every machine at
//!   the start of each tick's damage; another hit starts it again in full. Monsters are never
//!   stunned (their own flinch rules are `monsters`'). What a stun forbids is the contract's rule
//!   (`HitStun`), applied by the movement, weapon and ability modules.
//! - **Sounds** (crawler phase 6): [`CrawlerHealthConfig::hit_sound`], `block_sound` and
//!   `death_sound` (default `None`: silent), heard where they happen on every machine from the
//!   synced [`CombatSoundCounts`] (see `sounds.rs`; a death with a killer is heard from the killer).
//!
//! Commands: `crawler_health.hurt <entity> <amount>` (a hit from the world, for scripts),
//! `crawler_health.test_heal` (a player request: full health and alive again; clients may send it
//! only with [`CrawlerHealthConfig::test_commands`]), `assert.crawler_health <entity> <points>`,
//! `assert.crawler_dead <entity>`, `assert.hit_stun <entity> <on|off>`. Readout: "Health 90 / 100"
//! at the top right (HUD widget `hud_1_health`; the crawler readouts are ordered by their `hud_<n>_` ids).

mod commands;
mod recovery;
mod rules;
mod sounds;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppNetExt, AppNetStateExt, AppUiExt, HudAnchor, HudKind, HudWidget,
    PanelAnchor, PanelDirection, UiButtonEntry, UiPanel,
};
use retreat_gameplay_api::{GameplaySystems, SoundCue, add_gameplay_contract, validate_cues};

pub use recovery::HealthRecovery;
pub use rules::HEALTH_WIDGET;
pub use sounds::CombatSoundCounts;

/// Placeholder numbers and switches (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct CrawlerHealthConfig {
    /// Hit points of a character without `CharacterStats` (no progression module).
    pub base_max_health: u32,
    /// The test heal from clients and its panel (off by default; a testbed turns it on).
    pub test_commands: bool,
    /// The percent of lost hit points that slowly come back by themselves (placeholder).
    pub recovery_percent: u32,
    /// Hit points per second that recovery gives back (placeholder; very slow).
    pub recovery_per_second: f32,
    /// Seconds a player is stunned by a hit that took hit points (contract `HitStun`; the game
    /// gives its hit reaction clip's length). 0: never stunned.
    pub hit_stun_seconds: f32,
    /// A hit that took hit points without killing, heard from the one hit.
    pub hit_sound: Option<SoundCue>,
    /// A hit a raised guard stopped, heard from the one who blocked.
    pub block_sound: Option<SoundCue>,
    /// A death, heard where it happened (this machine's own death: everywhere).
    pub death_sound: Option<SoundCue>,
}

impl Default for CrawlerHealthConfig {
    fn default() -> Self {
        Self {
            base_max_health: 100,
            test_commands: false,
            recovery_percent: 30,
            recovery_per_second: 0.5,
            hit_stun_seconds: 0.0,
            hit_sound: None,
            block_sound: None,
            death_sound: None,
        }
    }
}

const TEST_PANEL: &str = "crawler_health_test";
const TEST_ENTRIES: &[UiButtonEntry] = &[UiButtonEntry {
    id: "heal",
    label: "Full heal (test)",
    command_line: "crawler_health.test_heal",
}];

/// Adds crawler health. Insert a [`CrawlerHealthConfig`] first to change it.
pub struct CrawlerHealthModulePlugin;

impl Plugin for CrawlerHealthModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<CrawlerHealthConfig>();
        let config = app.world().resource::<CrawlerHealthConfig>().clone();
        if config.base_max_health == 0 {
            panic!("invalid CrawlerHealthConfig: base_max_health must be at least 1");
        }
        if !(config.recovery_per_second.is_finite() && config.recovery_per_second >= 0.0) {
            panic!("invalid CrawlerHealthConfig: recovery_per_second must be 0 or more");
        }
        if !(config.hit_stun_seconds.is_finite() && config.hit_stun_seconds >= 0.0) {
            panic!(
                "invalid CrawlerHealthConfig: hit_stun_seconds must be 0 or more seconds, got {}",
                config.hit_stun_seconds
            );
        }
        for (field, cue) in [
            ("hit_sound", &config.hit_sound),
            ("block_sound", &config.block_sound),
            ("death_sound", &config.death_sound),
        ] {
            if let Err(problem) = validate_cues([cue]) {
                panic!("invalid CrawlerHealthConfig: {field}: {problem}");
            }
        }
        app.register_net_state::<HealthRecovery>()
            .register_net_state::<CombatSoundCounts>()
            .register_command(
                "crawler_health.hurt",
                "crawler_health.hurt <entity> <amount>",
                commands::hurt_command,
            )
            .register_command(
                "crawler_health.test_heal",
                "crawler_health.test_heal",
                commands::test_heal_command,
            )
            .register_command(
                "assert.crawler_health",
                "assert.crawler_health <entity> <points>",
                commands::assert_health_command,
            )
            .register_command(
                "assert.crawler_health_below",
                "assert.crawler_health_below <entity> <points>",
                commands::assert_health_below_command,
            )
            .register_command(
                "assert.crawler_dead",
                "assert.crawler_dead <entity>",
                commands::assert_dead_command,
            )
            .register_command(
                "assert.hit_stun",
                "assert.hit_stun <entity> <on|off>",
                commands::assert_hit_stun_command,
            )
            .register_panel(UiPanel {
                id: TEST_PANEL,
                title: Some("Health (test)"),
                anchor: PanelAnchor::TopLeft,
                direction: PanelDirection::Column,
                entries: TEST_ENTRIES,
                visible: false,
            })
            .register_hud_widget(HudWidget {
                id: HEALTH_WIDGET,
                anchor: HudAnchor::TopRight,
                kind: HudKind::Text { font_size: 20.0 },
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                (
                    rules::attach_player_health,
                    sounds::attach_sound_counts,
                    rules::follow_max_health,
                    rules::count_down_hit_stun,
                    rules::apply_hits,
                    recovery::recover,
                    sounds::play_combat_sounds,
                )
                    .chain()
                    .in_set(GameplaySystems::Damage),
            )
            .add_systems(
                FixedUpdate,
                rules::revive_requested.in_set(GameplaySystems::Respawned),
            )
            .add_systems(Update, (rules::show_readout, rules::show_test_panel));
        if config.test_commands {
            app.allow_client_command("crawler_health.test_heal");
        }
    }
}
