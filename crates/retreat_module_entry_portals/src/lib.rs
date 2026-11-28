//! Entry portals (crawler plan phase 4; the bible's entry rules).
//!
//! - **Static portals in the city** (map data: the contract's `EntryPortalSpots`, each leading to
//!   one dungeon area). Standing in one shows the "Portal" panel; its button (or `portal.enter`, a
//!   player request routed to the server) enters it.
//! - **Entry is free** (decided with the user 2026-11-28); only the dungeon's **maximum entry
//!   level** (`AreaRules::max_entry_level`) refuses a character above it. Underleveled entry is
//!   allowed. A refusal is the player's notice ([`PortalNotice`], shown at the top center while the
//!   character stands in the portal), never a command error. Notices and announcements are short
//!   (they must fit the HUD's text box, `HUD_TEXT_WIDTH`, or they run over the corner panels).
//! - **Random arrival point:** a random spawn point of the dungeon area (seeded dice,
//!   `random_arrival`). An **entrance portal appears there and everyone in the dungeon is told
//!   where**: an entity `entrance_<n>` with the contract's `MapMarker` (entrance portal, for the
//!   minimap) and `Announcement`, sent to every client in that dungeon however far
//!   (`NetZoneWide`), for [`EntryPortalsConfig::entrance_seconds`]. It is only a marker: nobody
//!   leaves through it.
//! - **Protection:** the arriving character gets the contract's `Protection` for
//!   [`EntryPortalsConfig::protection_seconds`] (the bible's 4 s): no hit lands on it
//!   (`crawler_health`). It ends at once when the character attacks (the contract's
//!   `AttackStarted`, from every attack and ability). Counted on every machine (shared state).
//!
//! Commands: `portal.enter`, `assert.protected <entity>`, `assert.unprotected <entity>`,
//! `assert.entrance_portals <count>` (entrance portals this machine sees),
//! `assert.portal_notice <text...>` (this machine's player).

mod commands;
mod looks;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppNetExt, AppNetStateExt, AppUiExt, HudAnchor, HudKind, HudWidget,
    NetState, PanelAnchor, PanelDirection, RetiredEntity, UiButtonEntry, UiPanel,
};
use retreat_gameplay_api::{AttackStarted, GameplaySystems, Protection, add_gameplay_contract};
use serde::{Deserialize, Serialize};

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct EntryPortalsConfig {
    /// How long an arrival is protected (the bible: 4 s).
    pub protection_seconds: f32,
    /// How long an entrance portal stays announced and on the minimap (placeholder).
    pub entrance_seconds: f32,
}

impl Default for EntryPortalsConfig {
    fn default() -> Self {
        Self {
            protection_seconds: 4.0,
            entrance_seconds: 20.0,
        }
    }
}

/// The last refusal of a portal for this character (on its body; shared). `serial` grows with
/// each, so the same text twice shows twice.
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct PortalNotice {
    pub text: String,
    pub serial: u32,
}

impl NetState for PortalNotice {
    const ID: &'static str = "entry_portals.notice";
}

/// On an entrance portal, where the game is decided: the ticks it has left.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct EntrancePortal {
    pub ticks_left: u32,
}

pub(crate) const PANEL: &str = "entry_portal";
pub(crate) const NOTICE_WIDGET: &str = "entry_portal_notice";
const PANEL_ENTRIES: &[UiButtonEntry] = &[UiButtonEntry {
    id: "enter",
    label: "Enter the portal",
    command_line: "portal.enter",
}];

/// Adds entry portals.
pub struct EntryPortalsModulePlugin;

impl Plugin for EntryPortalsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<EntryPortalsConfig>();
        let config = app.world().resource::<EntryPortalsConfig>().clone();
        for (name, value) in [
            ("protection_seconds", config.protection_seconds),
            ("entrance_seconds", config.entrance_seconds),
        ] {
            if !(value.is_finite() && value >= 0.0) {
                panic!("invalid EntryPortalsConfig: {name} must be 0 or more, got {value}");
            }
        }
        app.register_net_state::<PortalNotice>()
            .register_command("portal.enter", "portal.enter", commands::enter_command)
            .allow_client_command("portal.enter")
            .register_command(
                "assert.protected",
                "assert.protected <entity>",
                commands::assert_protected,
            )
            .register_command(
                "assert.unprotected",
                "assert.unprotected <entity>",
                commands::assert_unprotected,
            )
            .register_command(
                "assert.entrance_portals",
                "assert.entrance_portals <count>",
                commands::assert_entrance_portals,
            )
            .register_command(
                "assert.portal_notice",
                "assert.portal_notice <text...>",
                commands::assert_notice,
            )
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Portal"),
                anchor: PanelAnchor::TopLeft,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .register_hud_widget(HudWidget {
                id: NOTICE_WIDGET,
                anchor: HudAnchor::TopCenter,
                kind: HudKind::Text { font_size: 18.0 },
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                (protect_until_attack, commands::age_entrance_portals)
                    .chain()
                    .in_set(GameplaySystems::Act),
            )
            .add_systems(
                Update,
                (
                    looks::place_city_portals,
                    looks::dress_entrance_portals,
                    looks::show_panel,
                ),
            );
    }
}

/// Every machine: protection counts down and ends at once when its character attacks.
fn protect_until_attack(
    mut attacks: MessageReader<AttackStarted>,
    mut protected: Query<(Entity, &mut Protection), Without<RetiredEntity>>,
    mut commands: Commands,
) {
    let attackers: Vec<Entity> = attacks.read().map(|attack| attack.attacker).collect();
    for (entity, mut protection) in &mut protected {
        if attackers.contains(&entity) || protection.ticks_left <= 1 {
            commands.entity(entity).remove::<Protection>();
        } else {
            protection.ticks_left -= 1;
        }
    }
}

/// Whether a character of `level` may enter an area allowing at most `max_entry_level` (pure; the
/// bible: too-high characters cannot enter lower tiers, underleveled entry is allowed).
pub fn may_enter(level: u32, max_entry_level: Option<u32>) -> bool {
    max_entry_level.is_none_or(|max| level <= max)
}
