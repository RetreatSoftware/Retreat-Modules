//! Entry portals (crawler plan phase 4; the bible's entry rules).
//!
//! - **City portals**: static ones (map data: the contract's `EntryPortalSpots`, each leading to
//!   one dungeon area) and the open **gates** (the contract's `EntryGate` entities of the `gates`
//!   module, GDD section 3; `portal_place.rs`): both are entered the same way. Standing in one shows the "Portal" panel; its button, key F
//!   (`portal.interact`) or `portal.enter` (player requests routed to the server) **channels** the
//!   trip for [`EntryPortalsConfig::enter_seconds`] (2 s, placeholder) with a progress bar (the
//!   contract's `Channel`, drawn by `crawler_hud`; the user's reference
//!   `World_Interactions_Reference.md`, 2026-12-02), and the character enters when it completes.
//!   Moving, being hit, attacking, dying or pressing again cancels it with no effect
//!   (`channel.rs`). Leaving by the entrance is channeled the same way
//!   ([`EntryPortalsConfig::leave_seconds`]); it may start only while the way out is open, and
//!   completes even if the way out closes meanwhile. A channel of 0 seconds is an instant trip.
//! - **Entry is free** (decided with the user 2026-11-28); only the dungeon's **maximum entry
//!   level** (`AreaRules::max_entry_level`) refuses a character above it. Underleveled entry is
//!   allowed. A refusal is the player's notice ([`PortalNotice`], shown at the top center while the
//!   character stands in the portal), never a command error. Notices and announcements are short
//!   (they must fit the HUD's text box, `HUD_TEXT_WIDTH`, or they run over the corner panels).
//! - **Fixed entrance** (decided with the user 2026-11-28, changing the bible's random arrival
//!   point): each dungeon has one permanent entrance portal (the contract's `DungeonEntrances`, map
//!   data), an entity `entrance_<name>` with the contract's `MapMarker` sent to the whole dungeon
//!   (`NetZoneWide`), so every minimap there shows it. **Everyone entering arrives there.** Each
//!   arrival is **announced to everyone in the dungeon** (an `Announcement` entity `arrival_<n>` at
//!   the entrance, zone-wide, for [`EntryPortalsConfig::announcement_seconds`]).
//! - **The way out:** the entrance takes a character back to the city (`portal.leave`, the
//!   "Entrance" panel while standing in it) only right after its own arrival: for
//!   [`EntryPortalsConfig::way_out_seconds`] (the user's 5 s, placeholder; [`WayOut`], counted on
//!   every machine). After that it cannot be used to leave (the notice says so).
//! - **Protection:** the arriving character gets the contract's `Protection` for
//!   [`EntryPortalsConfig::protection_seconds`] (the bible's 4 s): no hit lands on it
//!   (`crawler_health`). It ends at once when the character attacks (the contract's
//!   `AttackStarted`, from every attack and ability). Counted on every machine (shared state).
//!
//! - **Sound** (crawler phase 6): [`EntryPortalsConfig::portal_sound`] (default `None`: silent),
//!   heard where the character arrives when its synced [`PortalTrips`] rises (entering and leaving
//!   by the entrance; in practice by the traveller: see `sounds.rs`).
//!
//! Commands: `portal.enter`, `portal.leave`, `portal.interact` (key F), `assert.protected <entity>`,
//! `assert.unprotected <entity>`, `assert.way_out <entity> <yes|no>`,
//! `assert.entrance_portals <count>` (entrance portals this machine sees),
//! `assert.portal_notice <text...>` (this machine's player).

mod channel;
mod commands;
mod entrance;
mod looks;
mod portal_place;
mod sounds;

pub use entrance::{ARRIVAL_TEXT, WayOut, entrance_entity_name};
pub use sounds::PortalTrips;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, AppUiExt, HudAnchor, HudKind,
    HudWidget, InputAction, InputKey, NetState, PanelAnchor, PanelDirection, RetiredEntity,
    UiButtonEntry, UiPanel,
};
use retreat_gameplay_api::{
    AttackStarted, GameplaySystems, Protection, SoundCue, add_gameplay_contract, validate_cues,
};
use serde::{Deserialize, Serialize};

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct EntryPortalsConfig {
    /// How long an arrival is protected (the bible: 4 s).
    pub protection_seconds: f32,
    /// How long an arrival stays announced (placeholder).
    pub announcement_seconds: f32,
    /// How long after arriving a character may still leave through the entrance (the user's 5 s,
    /// placeholder).
    pub way_out_seconds: f32,
    /// How long entering a dungeon through a city portal is channeled (the user's 2 s, placeholder;
    /// 0: at the press). Moving, being hit or attacking cancels it.
    pub enter_seconds: f32,
    /// How long leaving through the entrance is channeled (placeholder, like entering; 0: at the
    /// press). It may start only while the way out is open.
    pub leave_seconds: f32,
    /// How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    pub cancel_move_metres: f32,
    /// A trip through a portal, heard where the character arrives (`None`: silent).
    pub portal_sound: Option<SoundCue>,
}

impl Default for EntryPortalsConfig {
    fn default() -> Self {
        Self {
            protection_seconds: 4.0,
            announcement_seconds: 20.0,
            way_out_seconds: 5.0,
            enter_seconds: 2.0,
            leave_seconds: 2.0,
            cancel_move_metres: 0.3,
            portal_sound: None,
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

pub(crate) const PANEL: &str = "entry_portal";
pub(crate) const NOTICE_WIDGET: &str = "entry_portal_notice";
pub(crate) const EXIT_PANEL: &str = "entrance_exit";
const EXIT_ENTRIES: &[UiButtonEntry] = &[UiButtonEntry {
    id: "leave",
    label: "Leave the dungeon [{key:portal_interact}]",
    command_line: "portal.leave",
}];
const PANEL_ENTRIES: &[UiButtonEntry] = &[UiButtonEntry {
    id: "enter",
    label: "Enter the portal [{key:portal_interact}]",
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
            ("announcement_seconds", config.announcement_seconds),
            ("way_out_seconds", config.way_out_seconds),
            ("enter_seconds", config.enter_seconds),
            ("leave_seconds", config.leave_seconds),
            ("cancel_move_metres", config.cancel_move_metres),
        ] {
            if !(value.is_finite() && value >= 0.0) {
                panic!("invalid EntryPortalsConfig: {name} must be 0 or more, got {value}");
            }
        }
        if let Err(problem) = validate_cues([&config.portal_sound]) {
            panic!("invalid EntryPortalsConfig: portal_sound: {problem}");
        }
        app.register_net_state::<PortalNotice>()
            .register_net_state::<WayOut>()
            .register_net_state::<PortalTrips>()
            .register_command("portal.enter", "portal.enter", commands::enter_command)
            .allow_client_command("portal.enter")
            .register_command("portal.leave", "portal.leave", commands::leave_command)
            .allow_client_command("portal.leave")
            .register_command(
                "portal.interact",
                "portal.interact",
                commands::interact_command,
            )
            .allow_client_command("portal.interact")
            .register_action(InputAction {
                id: "portal_interact",
                command_line: "portal.interact",
                default_keys: &[InputKey::F],
            })
            .init_resource::<channel::ChannelEvents>()
            .register_command(
                "assert.way_out",
                "assert.way_out <entity> <yes|no>",
                commands::assert_way_out,
            )
            .register_panel(UiPanel {
                id: EXIT_PANEL,
                title: Some("Entrance"),
                anchor: PanelAnchor::TopLeft,
                direction: PanelDirection::Column,
                entries: EXIT_ENTRIES,
                visible: false,
            })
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
                (
                    entrance::keep_entrances,
                    protect_until_attack,
                    count_down_way_out,
                    entrance::age_announcements,
                    sounds::attach_trips,
                )
                    .chain()
                    .in_set(GameplaySystems::Act),
            )
            .add_systems(
                FixedUpdate,
                (channel::read_events, channel::run_channels)
                    .chain()
                    .in_set(GameplaySystems::Rewards),
            )
            .add_systems(
                FixedUpdate,
                sounds::play_trip_sounds.after(GameplaySystems::Respawned),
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

/// Every machine: the way out through the entrance closes after its time.
fn count_down_way_out(
    mut open: Query<(Entity, &mut WayOut), Without<RetiredEntity>>,
    mut commands: Commands,
) {
    for (entity, mut way_out) in &mut open {
        if way_out.ticks_left <= 1 {
            commands.entity(entity).remove::<WayOut>();
        } else {
            way_out.ticks_left -= 1;
        }
    }
}

/// Whether a character of `level` may enter an area allowing at most `max_entry_level` (pure; the
/// bible: too-high characters cannot enter lower tiers, underleveled entry is allowed).
pub fn may_enter(level: u32, max_entry_level: Option<u32>) -> bool {
    max_entry_level.is_none_or(|max| level <= max)
}
