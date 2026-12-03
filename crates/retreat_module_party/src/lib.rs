//! Party (crawler plan, phase 5): players group up. Decided with the user: **members cannot hurt
//! each other and see each other on the minimap.**
//!
//! - **Invite** (`party.invite <name>`, the "Invite (name)" field of the "Party" panel): a player
//!   invites a playing character of this world by name (any area). Only a party's **leader**
//!   invites; a character in no party may invite, and the party is made when the invitation is
//!   accepted, with the inviter as leader. A newer invitation replaces an older one; an invitation
//!   lasts [`PartyConfig::invite_seconds`]. At most [`PartyConfig::max_members`] members.
//! - **Answer** (`party.accept`, `party.decline`): the invited player's "Party" panel opens by
//!   itself and shows who invites.
//! - **Leave and kick** (`party.leave`; `party.kick <name>`, the "Remove (name)" field, leader
//!   only): a leader who leaves hands the lead to the member who joined next; a party of one ends.
//! - **Logout** (session default, asked of the user): a character that stops playing leaves its
//!   party. A body lingering in a dungeon still plays, so it stays in the party until it leaves.
//! - **No harm between members:** every member's body carries the contract's `PartyMember`
//!   (shared), which the contract's `can_harm` reads (`same_party`).
//! - **Minimap:** for every member and every other member it sees, an entity
//!   `party_mark_<viewer>_<member>` with the contract's `MapMarker` (kind `PartyMember`) at the
//!   member's feet, private to the viewer's player (`NetPrivateTo`) and sent whatever the distance
//!   in that area (`NetZoneWide`); the minimap draws the ones in its area.
//! - **What a player sees of its party:** `party_view_<character>` with [`PartyView`] (members,
//!   leader first; who invites; the last refusal), private to its player, shown as one HUD line at
//!   the bottom right ([`party_line`]).
//!
//! Parties are not saved (they end when the server stops). Requests follow the crawler's routing
//! rule (decided on the server for the sender); a refusal is the player's [`PartyView::notice`],
//! never an error, except without a playing character. Key `G` (action `party_toggle`) or
//! `party.toggle` shows and hides the panel. Assertions (this machine's player):
//! `assert.party_members <names...|nobody>`, `assert.party_invited <name|nobody>`,
//! `assert.party_notice <text...>`.

mod book;
mod commands;
mod sync;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, AppUiExt, HudAnchor, HudKind,
    HudWidget, InputAction, InputKey, NetState, PanelAnchor, PanelDirection, UiButtonEntry,
    UiPanel, UiTextField,
};
use retreat_gameplay_api::{CharacterId, GameplaySystems, add_gameplay_contract};
use serde::{Deserialize, Serialize};

pub use book::{Invite, Party, PartyBook};
pub use sync::party_line;

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct PartyConfig {
    /// The most members a party has (leader included).
    pub max_members: usize,
    /// How long an invitation waits for an answer.
    pub invite_seconds: f32,
    /// How long a refusal stays in the HUD line.
    pub notice_seconds: f32,
}

impl Default for PartyConfig {
    fn default() -> Self {
        Self {
            max_members: 4,
            invite_seconds: 60.0,
            notice_seconds: 5.0,
        }
    }
}

/// What a player sees of its party (on `party_view_<character>`; shared, private to the player).
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct PartyView {
    pub character: CharacterId,
    /// Names of the members, the leader first (empty: in no party).
    pub members: Vec<String>,
    /// Who invites this character (empty: nobody).
    pub invited_by: String,
    /// The last refusal of a party request (empty: none).
    pub notice: String,
    /// Grows with every refusal, so the same text twice is shown twice.
    pub notice_serial: u32,
}

impl NetState for PartyView {
    const ID: &'static str = "party.view";
}

/// The entity name of a character's party view.
pub fn party_view_name(character: &CharacterId) -> String {
    format!("party_view_{}", character.0)
}

/// The entity name of the mark `viewer` sees of party member `member`.
pub fn party_mark_name(viewer: &CharacterId, member: &CharacterId) -> String {
    format!("party_mark_{}_{}", viewer.0, member.0)
}

pub(crate) const PANEL: &str = "party";
const PANEL_ENTRIES: &[UiButtonEntry] = &[
    UiButtonEntry {
        id: "accept",
        label: "Accept invitation",
        command_line: "party.accept",
    },
    UiButtonEntry {
        id: "decline",
        label: "Decline invitation",
        command_line: "party.decline",
    },
    UiButtonEntry {
        id: "leave",
        label: "Leave the party",
        command_line: "party.leave",
    },
];
const PANEL_FIELDS: &[UiTextField] = &[
    UiTextField {
        id: "invite",
        placeholder: "Invite (name)",
        max_chars: 16,
        submit_command: "party.invite",
        clear_on_submit: true,
        empty_submit_line: None,
    },
    UiTextField {
        id: "kick",
        placeholder: "Remove (name)",
        max_chars: 16,
        submit_command: "party.kick",
        clear_on_submit: true,
        empty_submit_line: None,
    },
];
/// The HUD line of the party (bottom right, above the minimap).
pub const PARTY_WIDGET: &str = "party_line";

/// Adds parties and the `party.*` commands.
pub struct PartyModulePlugin;

impl Plugin for PartyModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<PartyConfig>()
            .init_resource::<PartyBook>()
            .init_resource::<sync::PanelWanted>()
            .register_net_state::<PartyView>()
            .register_command(
                "party.invite",
                "party.invite <name>",
                commands::invite_command,
            )
            .register_command("party.accept", "party.accept", commands::accept_command)
            .register_command("party.decline", "party.decline", commands::decline_command)
            .register_command("party.leave", "party.leave", commands::leave_command)
            .register_command("party.kick", "party.kick <name>", commands::kick_command)
            .allow_client_command("party.invite")
            .allow_client_command("party.accept")
            .allow_client_command("party.decline")
            .allow_client_command("party.leave")
            .allow_client_command("party.kick")
            .register_command("party.toggle", "party.toggle", commands::toggle_command)
            .register_command(
                "assert.party_members",
                "assert.party_members <names...|nobody>",
                commands::assert_members,
            )
            .register_command(
                "assert.party_invited",
                "assert.party_invited <name|nobody>",
                commands::assert_invited,
            )
            .register_command(
                "assert.party_notice",
                "assert.party_notice <text...>",
                commands::assert_notice,
            )
            .register_action(InputAction {
                id: "party_toggle",
                command_line: "party.toggle",
                default_keys: &[InputKey::G],
            })
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Party ({key:party_toggle})"),
                anchor: PanelAnchor::TopRight,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .register_text_fields(PANEL, PANEL_FIELDS)
            .register_hud_widget(HudWidget {
                id: PARTY_WIDGET,
                anchor: HudAnchor::BottomRight,
                kind: HudKind::Text { font_size: 18.0 },
                visible: false,
            })
            .add_systems(FixedUpdate, sync::keep_parties.in_set(GameplaySystems::Act))
            .add_systems(
                Update,
                sync::show_party.in_set(retreat_engine_api::UiGridSystems::ReadViews),
            );
    }
}
