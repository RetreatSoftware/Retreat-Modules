//! Direct trade (crawler plan, phase 5): two players hand each other items. Decided with the user:
//! **only in the city; items and carried gold can be offered; both confirm; atomic swap.**
//!
//! - **Asking** (`trade.request <name>`, the "Trade with (name)" field of the "Trade" panel, key
//!   `T`): both must stand in a safe area (the city) **and near each other**, within
//!   [`DirectTradeConfig::reach`] (decided with the user 2026-11-28). The asked player's panel opens
//!   by itself: `trade.accept` / `trade.decline` (accepting checks the distance again). A request
//!   lasts [`DirectTradeConfig::request_seconds`].
//! - **Offering:** each side has its **offer** container `trade_offer/<character>` (the contract's
//!   kind `TradeOffer`: saved in record part [`TRADE_RECORD_PART`] of the character and **carried**,
//!   so a death drops it like the bag and it is never a safe pocket). Dragging a bag item onto the
//!   "Your offer" window (`trade.put <uid> <x> <y> <0|1>`) and back into the bag are ordinary atomic
//!   item moves; carried gold is offered as its gold stacks (split a stack first to offer part).
//!   The other side sees a display copy of the offer (`trade_view/<character>`, kind `TradeView`,
//!   not saved), titled with the partner's name, its footer saying whether the partner confirmed.
//! - **Confirming** (`trade.confirm`): any change of either offer takes both confirmations back,
//!   and a client's confirmation carries the signature of the partner's offer as it showed it
//!   ([`offer_signature`]), so it never counts for an offer that changed on the way.
//!   When both confirmed, everything changes hands in **one atomic write** of both offers and both
//!   bags (each item keeps its uid, placed at the first free place of the other's bag); if it does
//!   not fit, nothing moves, both confirmations are taken back and both are told.
//! - **Ending:** `trade.cancel`, leaving the city, walking out of reach of each other, or stopping
//!   playing ends the trade; whatever stays in an offer outside a trade goes back to the bag, and
//!   what does not fit there goes to the account's town chest (the contract's
//!   `deliver_to_town_chest`; session choice: an offer is never extra room to carry).
//! - **What a player sees:** [`TradeState`] on `trade_state_<character>` (private) and one HUD line
//!   at the bottom right ([`trade_line`]).
//!
//! - **Sound** (crawler phase 6): [`DirectTradeConfig::done_sound`] (default `None`: silent), heard
//!   by each of the two players when the swap happened, the same everywhere, from the synced,
//!   private [`TradeState::trades_done`] (`sounds.rs`).
//!
//! Refusals are the player's [`TradeState::notice`], never errors (except without a playing
//! character). Assertions (this machine's player): `assert.trade_partner <name|nobody>`,
//! `assert.trade_offered <count>` (items in the partner's offer as seen here),
//! `assert.trade_notice <text...>`.

mod book;
mod session;
mod sounds;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, AppUiExt, HudAnchor, HudKind,
    HudWidget, InputAction, InputKey, NetState, PanelAnchor, PanelDirection, UiButtonEntry,
    UiPanel, UiTextField,
};
use retreat_gameplay_api::{
    CharacterId, GameplaySystems, SoundCue, add_gameplay_contract, validate_cues,
};
use serde::{Deserialize, Serialize};

pub use book::{OfferSeen, Trade, TradeBook, TradeRequest};
pub use session::{offer_signature, trade_line};

/// This module's record part (the offer container).
pub const TRADE_RECORD_PART: &str = "direct_trade";

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct DirectTradeConfig {
    /// The offer grid.
    pub columns: u32,
    pub rows: u32,
    /// How long a request waits for an answer.
    pub request_seconds: f32,
    /// How near the two players must stand (metres, horizontal; decided with the user: near each
    /// other, about 5 m).
    pub reach: f32,
    /// How long a notice stays in the HUD line.
    pub notice_seconds: f32,
    /// The swap happened, heard by each of the two players (`None`: silent).
    pub done_sound: Option<SoundCue>,
}

impl Default for DirectTradeConfig {
    fn default() -> Self {
        Self {
            columns: 6,
            rows: 4,
            request_seconds: 30.0,
            reach: 5.0,
            notice_seconds: 5.0,
            done_sound: None,
        }
    }
}

/// What a player sees of trading (on `trade_state_<character>`; shared, private to the player).
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TradeState {
    pub character: CharacterId,
    /// Who asks this character to trade (empty: nobody).
    pub requested_by: String,
    /// The trade partner (empty: not trading).
    pub partner: String,
    pub you_confirmed: bool,
    pub they_confirmed: bool,
    /// The last refusal or problem (empty: none).
    pub notice: String,
    /// Grows with every notice, so the same text twice is shown twice.
    pub notice_serial: u32,
    /// Trades this character finished in this session (its sound's id).
    pub trades_done: u32,
}

impl NetState for TradeState {
    const ID: &'static str = "direct_trade.state";
    /// 2: `trades_done` (crawler phase 6).
    const VERSION: u8 = 2;
}

/// The entity name of a character's trade state.
pub fn trade_state_name(character: &CharacterId) -> String {
    format!("trade_state_{}", character.0)
}

pub(crate) const PANEL: &str = "direct_trade";
const PANEL_ENTRIES: &[UiButtonEntry] = &[
    UiButtonEntry {
        id: "accept",
        label: "Accept trade",
        command_line: "trade.accept",
    },
    UiButtonEntry {
        id: "decline",
        label: "Decline trade",
        command_line: "trade.decline",
    },
    UiButtonEntry {
        id: "confirm",
        label: "Confirm trade",
        command_line: "trade.confirm",
    },
    UiButtonEntry {
        id: "cancel",
        label: "Cancel trade",
        command_line: "trade.cancel",
    },
];
const PANEL_FIELDS: &[UiTextField] = &[UiTextField {
    id: "with",
    placeholder: "Trade with (name)",
    max_chars: 16,
    submit_command: "trade.request",
    clear_on_submit: true,
    empty_submit_line: None,
}];
/// The HUD line of trading (bottom right).
pub const TRADE_WIDGET: &str = "trade_line";

/// Adds direct trade and the `trade.*` commands.
pub struct DirectTradeModulePlugin;

impl Plugin for DirectTradeModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<DirectTradeConfig>();
        if let Err(problem) =
            validate_cues([&app.world().resource::<DirectTradeConfig>().done_sound])
        {
            panic!("invalid DirectTradeConfig: done_sound: {problem}");
        }
        app.init_resource::<session::TradeSwaps>()
            .init_resource::<TradeBook>()
            .init_resource::<session::TradeNotices>()
            .init_resource::<session::PanelWanted>()
            .register_net_state::<TradeState>()
            .register_command(
                "trade.request",
                "trade.request <name>",
                session::request_command,
            )
            .register_command("trade.accept", "trade.accept", session::accept_command)
            .register_command("trade.decline", "trade.decline", session::decline_command)
            .register_command(
                "trade.put",
                "trade.put <uid> <x> <y> <0|1>",
                session::put_command,
            )
            .register_command(
                "trade.confirm",
                "trade.confirm [offer signature]",
                session::confirm_command,
            )
            .register_command("trade.cancel", "trade.cancel", session::cancel_command)
            .allow_client_command("trade.request")
            .allow_client_command("trade.accept")
            .allow_client_command("trade.decline")
            .allow_client_command("trade.put")
            .allow_client_command("trade.confirm")
            .allow_client_command("trade.cancel")
            .register_command("trade.toggle", "trade.toggle", session::toggle_command)
            .register_command(
                "assert.trade_partner",
                "assert.trade_partner <name|nobody>",
                session::assert_partner,
            )
            .register_command(
                "assert.trade_offered",
                "assert.trade_offered <count>",
                session::assert_offered,
            )
            .register_command(
                "assert.trade_notice",
                "assert.trade_notice <text...>",
                session::assert_notice,
            )
            .register_action(InputAction {
                id: "trade_toggle",
                command_line: "trade.toggle",
                default_keys: &[InputKey::T],
            })
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Trade ({key:trade_toggle})"),
                anchor: PanelAnchor::TopRight,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .register_text_fields(PANEL, PANEL_FIELDS)
            .register_hud_widget(HudWidget {
                id: TRADE_WIDGET,
                anchor: HudAnchor::BottomRight,
                kind: HudKind::Text { font_size: 18.0 },
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                session::run_trades.in_set(GameplaySystems::Items),
            )
            .add_systems(
                FixedUpdate,
                sounds::play_trade_sounds.after(GameplaySystems::Respawned),
            )
            .add_systems(
                Update,
                session::show_trade.in_set(retreat_engine_api::UiGridSystems::ReadViews),
            );
    }
}
