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
//!
//! Commands: `crawler_health.hurt <entity> <amount>` (a hit from the world, for scripts),
//! `crawler_health.test_heal` (a player request: full health and alive again; clients may send it
//! only with [`CrawlerHealthConfig::test_commands`]), `assert.crawler_health <entity> <points>`,
//! `assert.crawler_dead <entity>`. Readout: "Health 90 / 100" at the top right (HUD widget
//! `hud_1_health`; the crawler readouts are ordered by their `hud_<n>_` ids).

mod commands;
mod recovery;
mod rules;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppNetExt, AppNetStateExt, AppUiExt, HudAnchor, HudKind, HudWidget,
    PanelAnchor, PanelDirection, UiButtonEntry, UiPanel,
};
use retreat_gameplay_api::{GameplaySystems, add_gameplay_contract};

pub use recovery::HealthRecovery;
pub use rules::HEALTH_WIDGET;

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
}

impl Default for CrawlerHealthConfig {
    fn default() -> Self {
        Self {
            base_max_health: 100,
            test_commands: false,
            recovery_percent: 30,
            recovery_per_second: 0.5,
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
        app.register_net_state::<HealthRecovery>()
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
                "assert.crawler_dead",
                "assert.crawler_dead <entity>",
                commands::assert_dead_command,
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
                    rules::follow_max_health,
                    rules::apply_hits,
                    recovery::recover,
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
