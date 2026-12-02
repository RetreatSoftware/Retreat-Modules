//! Chat (crawler plan, phase 5): text between players. Decided with the user: **world, local
//! (nearby), party and whisper channels; every channel works everywhere, also inside dungeons.**
//!
//! - **Speaking:** the chat field (panel `chat`, top right; `Enter` focuses it, action
//!   `chat_focus`) runs `chat.say <text>`: `/w <name> <text>` whispers, `/p` speaks to the party,
//!   `/l` nearby, `/world` to the world, plain text to the world ([`parse_said`]). Scripts and
//!   buttons may name a channel: `chat.world|local|party <text...>`, `chat.whisper <name> <text...>`.
//!   Requests follow the crawler's routing rule (the server decides for the sender).
//! - **Who receives a line** (the server): world: every character playing in this world; local:
//!   characters in the speaker's area within [`ChatConfig::local_radius`] ([`hears_local`]);
//!   party: the members of the speaker's party (the contract's `PartyMember`; refused outside a
//!   party); whisper: the named playing character and the speaker ("To Bob"). The speaker always
//!   sees its own line.
//! - **Privacy:** each character's lines are its own [`ChatLog`] on `chat_<character>`, private to
//!   its player (`NetPrivateTo`), holding the last [`ChatConfig::log_lines`]. Nobody else's machine
//!   ever receives a whisper.
//! - **Rate limit:** at most [`ChatConfig::max_lines`] lines per [`ChatConfig::window_seconds`] per
//!   character ([`rate_allows`]); a refusal (also an unknown name, no party, too long a line) is a
//!   `[System]` line in the speaker's own log, never an error, except without a playing character.
//! - **Showing:** the newest lines, wrapped to the HUD's width, as [`ChatConfig::shown_rows`] text
//!   rows at the bottom left (widgets `chat_row_<nn>`, the newest lowest), colored by channel. They
//!   step aside while item windows are open (the engine's `UiGrids` shows any), like the crawler
//!   HUD's bars, because the windows reach down to the bottom of the view.
//!
//! - **Sound** (crawler phase 6): [`ChatConfig::line_sound`] (default `None`: silent), heard by
//!   the player whose log a line from someone else (or a `[System]` line) reaches, the same
//!   everywhere; the player's own lines are silent (`sounds.rs`).
//!
//! Assertions (this machine's player): `assert.chat_line <text...>` (a line of its log reads
//! exactly so, e.g. `[From Ada] hi`), `assert.chat_no_line <text...>` (no line contains it).

mod deliver;
mod rules;
mod sounds;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, AppUiExt, HUD_TEXT_WIDTH,
    HudAnchor, HudKind, HudWidget, InputAction, InputKey, NetState, PanelAnchor, PanelDirection,
    UI_FONT_ADVANCE, UiPanel, UiTextField,
};
use retreat_gameplay_api::{
    CharacterId, GameplaySystems, SoundCue, add_gameplay_contract, validate_cues,
};
use serde::{Deserialize, Serialize};

pub use rules::{
    ChatChannel, ChatLine, Said, channel_color, hears_local, line_text, parse_said, rate_allows,
    shown_rows, wrap,
};

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct ChatConfig {
    /// How far local speech carries (metres, same area).
    pub local_radius: f32,
    /// At most this many lines per character in [`ChatConfig::window_seconds`].
    pub max_lines: usize,
    pub window_seconds: f32,
    /// The longest line (characters).
    pub max_chars: usize,
    /// How many lines each character's log keeps.
    pub log_lines: usize,
    /// How many HUD rows show the newest lines.
    pub shown_rows: usize,
    /// Font size of the rows.
    pub font_size: f32,
    /// A new line from someone else in the player's log, heard by that player (`None`: silent).
    pub line_sound: Option<SoundCue>,
}

impl Default for ChatConfig {
    fn default() -> Self {
        Self {
            local_radius: 30.0,
            max_lines: 5,
            window_seconds: 10.0,
            max_chars: CHAT_FIELD_CHARS,
            log_lines: 6,
            shown_rows: 7,
            font_size: 16.0,
            line_sound: None,
        }
    }
}

impl ChatConfig {
    /// How many characters fit in one HUD row.
    pub fn row_chars(&self) -> usize {
        (HUD_TEXT_WIDTH / (self.font_size * UI_FONT_ADVANCE)).floor() as usize
    }
}

/// The most characters the chat field holds.
pub const CHAT_FIELD_CHARS: usize = 100;

/// A character's chat lines (on `chat_<character>`; shared, private to its player).
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ChatLog {
    pub character: CharacterId,
    /// Oldest first.
    pub lines: Vec<ChatLine>,
    /// The serial of the next line.
    pub next_serial: u32,
}

impl NetState for ChatLog {
    const ID: &'static str = "chat.log";
}

/// The entity name of a character's chat log.
pub fn chat_log_name(character: &CharacterId) -> String {
    format!("chat_{}", character.0)
}

/// The HUD widget of row `n`: 1 is the lowest (widgets at a bottom anchor stack upwards in id
/// order; the number is zero-padded so the order holds past 9 rows).
pub fn chat_row_widget(n: usize) -> String {
    format!("chat_row_{n:02}")
}

pub(crate) const PANEL: &str = "chat";
const PANEL_FIELDS: &[UiTextField] = &[UiTextField {
    id: "message",
    placeholder: "Chat  /p /l /w name",
    max_chars: CHAT_FIELD_CHARS,
    submit_command: "chat.say",
    clear_on_submit: true,
    empty_submit_line: None,
}];

/// Adds the chat and the `chat.*` commands.
pub struct ChatModulePlugin;

impl Plugin for ChatModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<ChatConfig>();
        if let Err(problem) = validate_cues([&app.world().resource::<ChatConfig>().line_sound]) {
            panic!("invalid ChatConfig: line_sound: {problem}");
        }
        app.init_resource::<deliver::ChatRates>()
            .register_net_state::<ChatLog>()
            .register_command("chat.say", "chat.say <text...>", deliver::say_command)
            .register_command("chat.world", "chat.world <text...>", deliver::world_command)
            .register_command("chat.local", "chat.local <text...>", deliver::local_command)
            .register_command("chat.party", "chat.party <text...>", deliver::party_command)
            .register_command(
                "chat.whisper",
                "chat.whisper <name> <text...>",
                deliver::whisper_command,
            )
            .allow_client_command("chat.say")
            .allow_client_command("chat.world")
            .allow_client_command("chat.local")
            .allow_client_command("chat.party")
            .allow_client_command("chat.whisper")
            .register_command(
                "assert.chat_line",
                "assert.chat_line <text...>",
                deliver::assert_line,
            )
            .register_command(
                "assert.chat_no_line",
                "assert.chat_no_line <text...>",
                deliver::assert_no_line,
            )
            .register_action(InputAction {
                id: "chat_focus",
                command_line: "ui.focus_field chat message",
                default_keys: &[InputKey::Enter],
            })
            .register_panel(UiPanel {
                id: PANEL,
                title: None,
                anchor: PanelAnchor::BottomLeft,
                direction: PanelDirection::Column,
                entries: &[],
                visible: false,
            })
            .register_text_fields(PANEL, PANEL_FIELDS);
        let rows = app.world().resource::<ChatConfig>().shown_rows;
        let font_size = app.world().resource::<ChatConfig>().font_size;
        for n in 1..=rows {
            let id: &'static str = Box::leak(chat_row_widget(n).into_boxed_str());
            app.register_hud_widget(HudWidget {
                id,
                anchor: HudAnchor::BottomLeft,
                kind: HudKind::Text { font_size },
                visible: false,
            });
        }
        app.add_systems(FixedUpdate, deliver::keep_logs.in_set(GameplaySystems::Act))
            .add_systems(
                FixedUpdate,
                sounds::play_chat_sounds.after(GameplaySystems::Respawned),
            )
            .add_systems(
                Update,
                deliver::show_chat.in_set(retreat_engine_api::UiGridSystems::ReadViews),
            );
    }
}
