//! Market (crawler plan, phase 5): players sell to each other through a market in the city.
//! Decided with the user: **listings work while the seller is offline; the market is used at a
//! market spot in the city; buyers pay with carried gold or the safe balance; the seller's
//! proceeds go into their safe balance** (the account's, shared by all its characters).
//!
//! - **Where:** at a market spot (the map's `ServiceSpots` of kind [`MARKET_SPOT_KIND`]) in a safe
//!   area; the "Market" panel shows there (open, close, the listing price).
//! - **Listings are records** of the world's market (`market/<world>`, part `l<uid>`, one per
//!   item, [`listing_record`]): the item in the contract's container format, the seller (account,
//!   character, name), the price and the market second it ends ([`MarketConfig::listing_seconds`]).
//!   Nothing of a listing lives in the seller's session, so it sells while the seller is offline
//!   and survives a server restart.
//! - **Listing** (type a price in the panel's field and press Enter: `market.price <gold>`, this
//!   machine's choice; then drop a bag item on the market window: `market.offer <uid> <x> <y> <0|1>`,
//!   which sends `market.list <uid> <price>`): the seller pays the **listing fee**
//!   ([`listing_fee`]: [`MarketConfig::fee_percent`] of the asking price, rounded up; decided with
//!   the user 2026-11-28: paid when listing and kept whether or not it sells), carried gold first,
//!   the safe balance for the rest; the item leaves the bag, the fee is paid and the listing is
//!   written in **one atomic batch** (the listing only if absent). Gold is not listed; at most
//!   [`MarketConfig::max_listings`] per character.
//! - **The market window** (`market.open`): the container `market/<character>` of the contract's
//!   kind `Market` (not saved), a display copy per offered listing ([`listing_offered`]), each with
//!   its price and seller (the contract's `ShopPrice`); read again every
//!   [`MarketConfig::refresh_seconds`]. It closes on `market.close`, when the character walks away
//!   or stops playing.
//! - **Buying** (dragging a copy into the bag; the contract's `ShopTakeRequested`): in **one
//!   atomic batch** the listing is removed (only if unchanged), the item (its own uid) goes into
//!   the buyer's bag, the buyer pays automatically (decided with the user: carried gold first, the
//!   safe balance for the rest) and the whole price goes into the seller account's balance (only if
//!   that record is unchanged). Two buyers at once: the second finds it gone.
//! - **Taking back:** a listing of the buyer's own account dragged into the bag comes back free
//!   (the fee is not returned).
//! - **Ended listings** go back to the seller account's town chest by themselves (decided with the
//!   user 2026-11-28; the contract's `deliver_to_town_chest`: the listing removed and the chest
//!   written in one atomic batch, below the chest's lowest item), checked every
//!   [`MarketConfig::refresh_seconds`].
//! - **The market clock** ([`MarketClock`]): seconds of market time, saved in `market/<world>` part
//!   `clock` every [`MarketConfig::clock_save_seconds`], so listing ends survive restarts (up to
//!   that much time is lost on a crash).
//!
//! - **Sound** (crawler phase 6): [`MarketConfig::purchase_sound`] (default `None`: silent), heard
//!   by the buyer only, the same everywhere, when a buy succeeded (not when taking one's own
//!   listing back; the synced, private [`MarketPurchases`] on its window; `sounds.rs`).
//!
//! Refusals are the player's item notice, never errors (except without a playing character).
//! Assertions (this machine's player): `assert.market_listings <count>` (copies in its market
//! window), `assert.market_listed <base> <gold>`.

mod listing;
mod shop;
mod sounds;

pub use sounds::MarketPurchases;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppNetExt, AppNetStateExt, AppUiExt, PanelAnchor, PanelDirection, UiButtonEntry,
    UiPanel, UiTextField,
};
use retreat_gameplay_api::{GameplaySystems, SoundCue, add_gameplay_contract, validate_cues};

pub use listing::{
    CLOCK_PART, LISTING_RECORD_VERSION, Listing, listing_fee, listing_from_record, listing_offered,
    listing_part, listing_record, listing_uid, market_record_owner,
};

/// The `ServiceSpots` kind of a market spot.
pub const MARKET_SPOT_KIND: &str = "market";

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct MarketConfig {
    /// Percent of the asking price the seller pays when listing (kept whether or not it sells).
    pub fee_percent: u64,
    /// How long a listing is offered to others.
    pub listing_seconds: f32,
    /// The most listings one character has at once.
    pub max_listings: usize,
    /// The highest price.
    pub max_price: u64,
    /// How often an open market window is read again.
    pub refresh_seconds: f32,
    /// How often the market clock is saved.
    pub clock_save_seconds: f32,
    /// Columns of the market window.
    pub columns: u32,
    /// The base of carried gold (never listed).
    pub gold_base: String,
    /// A buy succeeded, heard by the buyer (`None`: silent).
    pub purchase_sound: Option<SoundCue>,
}

impl Default for MarketConfig {
    fn default() -> Self {
        Self {
            fee_percent: 5,
            listing_seconds: 48.0 * 3600.0,
            max_listings: 10,
            max_price: 1_000_000,
            refresh_seconds: 1.0,
            clock_save_seconds: 60.0,
            columns: 8,
            gold_base: "gold".to_string(),
            purchase_sound: None,
        }
    }
}

/// Market time (server only): seconds since the world's market began, read from and saved to its
/// record (see the module docs).
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct MarketClock {
    /// Whether the saved clock was read.
    pub loaded: bool,
    pub seconds: f64,
    /// Market seconds when it was last saved.
    pub saved_at: f64,
}

impl MarketClock {
    /// The whole market second now.
    pub fn now(&self) -> u64 {
        self.seconds as u64
    }
}

/// The listing price this machine's player chose (UI state of this machine).
#[derive(Resource, Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct MarketListingPrice(pub Option<u64>);

pub(crate) const PANEL: &str = "market";
const PANEL_ENTRIES: &[UiButtonEntry] = &[
    UiButtonEntry {
        id: "open",
        label: "Open the market",
        command_line: "market.open",
    },
    UiButtonEntry {
        id: "close",
        label: "Close the market",
        command_line: "market.close",
    },
];
const PANEL_FIELDS: &[UiTextField] = &[UiTextField {
    id: "price",
    placeholder: "Listing price (Enter)",
    max_chars: 9,
    submit_command: "market.price",
    clear_on_submit: false,
    empty_submit_line: None,
}];

/// Adds the market and the `market.*` commands.
pub struct MarketModulePlugin;

impl Plugin for MarketModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<MarketConfig>();
        if let Err(problem) =
            validate_cues([&app.world().resource::<MarketConfig>().purchase_sound])
        {
            panic!("invalid MarketConfig: purchase_sound: {problem}");
        }
        app.register_net_state::<MarketPurchases>()
            .init_resource::<MarketClock>()
            .init_resource::<MarketListingPrice>()
            .register_command("market.open", "market.open", shop::open_command)
            .register_command("market.close", "market.close", shop::close_command)
            .register_command("market.price", "market.price <gold>", shop::price_command)
            .register_command(
                "market.offer",
                "market.offer <uid> <x> <y> <0|1>",
                shop::offer_command,
            )
            .register_command(
                "market.list",
                "market.list <uid> <price>",
                shop::list_command,
            )
            .allow_client_command("market.open")
            .allow_client_command("market.close")
            .allow_client_command("market.list")
            .register_command(
                "assert.market_listings",
                "assert.market_listings <count>",
                shop::assert_listings,
            )
            .register_command(
                "assert.market_listed",
                "assert.market_listed <base> <gold>",
                shop::assert_listed,
            )
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Market"),
                anchor: PanelAnchor::TopRight,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .register_text_fields(PANEL, PANEL_FIELDS)
            .add_systems(
                FixedUpdate,
                (
                    shop::run_clock,
                    shop::buy_taken_copies,
                    shop::close_when_away,
                    shop::refresh_windows,
                )
                    .chain()
                    .in_set(GameplaySystems::Items),
            )
            .add_systems(
                FixedUpdate,
                sounds::play_purchase_sounds.after(GameplaySystems::Respawned),
            )
            .add_systems(Update, shop::show_panel_at_market);
    }
}
