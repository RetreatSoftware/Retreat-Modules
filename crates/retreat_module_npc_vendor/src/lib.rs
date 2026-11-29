//! NPC vendor (crawler plan, phase 5): a vendor in the city sells its stock and buys players'
//! items. Decided with the user: **buyers pay with carried gold or the safe balance; gold from
//! selling goes into the safe balance** (the account's, the contract's balance record).
//!
//! - **Where:** at a vendor spot (the map's `ServiceSpots` of kind [`VENDOR_SPOT_KIND`]) in a safe
//!   area. The "Vendor" panel shows there: open the shop, close it.
//! - **The shop window** (`vendor.open`, a player request): the container `vendor/<character>` of
//!   the contract's kind `Vendor` (not saved), holding a display copy of every
//!   [`NpcVendorConfig::stock`] entry with its price (the contract's `ShopPrice`). It closes on
//!   `vendor.close`, when the character walks away or stops playing.
//! - **Buying:** dragging a copy into the bag (the contract's `ShopTakeRequested`, read in
//!   `GameplaySystems::Items`): a new item (new uid, the stock's base and rarity, no affixes, level
//!   requirement [`StockItem::level`]) goes where it was dropped (or the first free place) and the
//!   price is paid automatically (decided with the user 2026-11-28): carried gold first, the safe
//!   balance covers the rest; all in **one atomic write** (the contract's `buy_into_bag`). Stock is
//!   unlimited.
//! - **Selling:** dropping a bag item on the shop window (`vendor.sell <uid> <x> <y> <0|1>`): the
//!   item leaves the bag and [`sell_price`] goes into the account's safe balance, in **one atomic
//!   write** (only if the balance record is unchanged: every world shares it). Gold and items
//!   without a value are not bought.
//! - **Prices from item value** ([`item_value`], placeholders in the config): the base's value,
//!   times the rarity's percent, plus [`NpcVendorConfig::affix_percent`] per rolled affix, times the
//!   quantity; the vendor sells at [`NpcVendorConfig::buy_percent`] of it and buys at
//!   [`NpcVendorConfig::sell_percent`].
//!
//! - **Sound** (crawler phase 6): [`NpcVendorConfig::purchase_sound`] (default `None`: silent),
//!   heard by the buyer only, the same everywhere, when a buy succeeded (the synced, private
//!   [`VendorPurchases`] on its shop window; `sounds.rs`).
//!
//! Refusals are the player's item notice, never errors (except without a playing character).
//! Assertions (this machine's player): `assert.vendor_open`, `assert.vendor_closed`,
//! `assert.vendor_price <base> <gold>` (the shop shows a copy of that base at that price).

mod shop;
mod sounds;

pub use sounds::VendorPurchases;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppNetExt, AppNetStateExt, AppUiExt, PanelAnchor, PanelDirection, UiButtonEntry,
    UiPanel,
};
use retreat_gameplay_api::{
    GameplaySystems, GridItem, SoundCue, add_gameplay_contract, validate_cues,
};

/// The `ServiceSpots` kind of a vendor spot.
pub const VENDOR_SPOT_KIND: &str = "vendor";

/// One thing the vendor sells.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct StockItem {
    pub base: String,
    pub rarity: String,
    /// The level requirement of what it sells.
    pub level: u32,
}

/// The vendor's stock, values and prices (placeholders: the game inserts its own before adding the
/// plugin).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct NpcVendorConfig {
    pub stock: Vec<StockItem>,
    /// Gold value of one item of a base (a base not listed has no value).
    pub base_values: Vec<(String, u64)>,
    /// Percent of the base value an item of a rarity is worth (a rarity not listed: 100).
    pub rarity_percent: Vec<(String, u64)>,
    /// Percent of the value each rolled affix adds.
    pub affix_percent: u64,
    /// The vendor sells at this percent of the value.
    pub buy_percent: u64,
    /// The vendor buys at this percent of the value.
    pub sell_percent: u64,
    /// Columns of the shop window.
    pub columns: u32,
    /// The base of carried gold (never bought by the vendor).
    pub gold_base: String,
    /// A buy succeeded, heard by the buyer (`None`: silent).
    pub purchase_sound: Option<SoundCue>,
}

impl Default for NpcVendorConfig {
    fn default() -> Self {
        Self {
            stock: Vec::new(),
            base_values: Vec::new(),
            rarity_percent: Vec::new(),
            affix_percent: 10,
            buy_percent: 100,
            sell_percent: 40,
            columns: 6,
            gold_base: "gold".to_string(),
            purchase_sound: None,
        }
    }
}

/// What `item` is worth (`None`: its base has no value, or it is gold). Pure.
pub fn item_value(config: &NpcVendorConfig, item: &GridItem) -> Option<u64> {
    if item.base == config.gold_base {
        return None;
    }
    let base = config
        .base_values
        .iter()
        .find(|(base, _)| *base == item.base)
        .map(|(_, value)| *value)?;
    let rarity = config
        .rarity_percent
        .iter()
        .find(|(rarity, _)| *rarity == item.rarity)
        .map_or(100, |(_, percent)| *percent);
    let affixes = 100 + config.affix_percent * item.affixes.len() as u64;
    Some(base * rarity / 100 * affixes / 100 * u64::from(item.quantity.max(1)))
}

/// What the vendor asks for `item`. Pure.
pub fn buy_price(config: &NpcVendorConfig, item: &GridItem) -> Option<u64> {
    item_value(config, item).map(|value| value * config.buy_percent / 100)
}

/// What the vendor pays for `item`. Pure.
pub fn sell_price(config: &NpcVendorConfig, item: &GridItem) -> Option<u64> {
    item_value(config, item).map(|value| value * config.sell_percent / 100)
}

pub(crate) const PANEL: &str = "npc_vendor";
const PANEL_ENTRIES: &[UiButtonEntry] = &[
    UiButtonEntry {
        id: "open",
        label: "Open the shop",
        command_line: "vendor.open",
    },
    UiButtonEntry {
        id: "close",
        label: "Close the shop",
        command_line: "vendor.close",
    },
];

/// Adds vendors and the `vendor.*` commands.
pub struct NpcVendorModulePlugin;

impl Plugin for NpcVendorModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<NpcVendorConfig>();
        if let Err(problem) =
            validate_cues([&app.world().resource::<NpcVendorConfig>().purchase_sound])
        {
            panic!("invalid NpcVendorConfig: purchase_sound: {problem}");
        }
        app.register_net_state::<VendorPurchases>()
            .register_command("vendor.open", "vendor.open", shop::open_command)
            .register_command("vendor.close", "vendor.close", shop::close_command)
            .register_command(
                "vendor.sell",
                "vendor.sell <uid> <x> <y> <0|1>",
                shop::sell_command,
            )
            .allow_client_command("vendor.open")
            .allow_client_command("vendor.close")
            .allow_client_command("vendor.sell")
            .register_command(
                "assert.vendor_open",
                "assert.vendor_open",
                shop::assert_open,
            )
            .register_command(
                "assert.vendor_closed",
                "assert.vendor_closed",
                shop::assert_closed,
            )
            .register_command(
                "assert.vendor_price",
                "assert.vendor_price <base> <gold>",
                shop::assert_price,
            )
            .register_panel(UiPanel {
                id: PANEL,
                title: Some("Vendor"),
                anchor: PanelAnchor::TopRight,
                direction: PanelDirection::Column,
                entries: PANEL_ENTRIES,
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                (shop::buy_taken_copies, shop::close_when_away)
                    .chain()
                    .in_set(GameplaySystems::Items),
            )
            .add_systems(
                FixedUpdate,
                sounds::play_purchase_sounds.after(GameplaySystems::Respawned),
            )
            .add_systems(Update, shop::show_panel_at_vendor);
    }
}
