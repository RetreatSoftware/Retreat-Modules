//! Gates (Dungeon-Crawler GDD section 3, decided with the user 2026-12-02; they replace the fixed city
//! portal): portals into dungeons that appear in the city, are ranked E to S and close after a while.
//!
//! - **Dungeon slots** (decided with the user 2026-12-02: fixed slots): every dungeon a gate can lead
//!   to is an area of the map prepared in advance, listed in [`GatesConfig::slots`] with its true
//!   rank (the testbed: two per rank, so at most 12 gates, 2 per rank, as the GDD says). A gate takes
//!   a free slot; one slot has at most one gate.
//! - **Spawning** (where the game is decided): every [`GatesConfig::spawn_every_seconds`] (the GDD's
//!   5 min) a gate appears, if a slot and a spot are free, at a random free public spot of the city
//!   ([`GatesConfig::spots`], game data) leading to a random free slot (seeded dice).
//!   [`GatesConfig::first_gate`] opens one gate at once when the map is loaded (the clock starts then).
//!   A gate is an entity `gate_<n>` with the contract's `EntryGate` (shared, with `NetPose`), which
//!   `entry_portals` lets characters enter like a city portal.
//! - **Rank**: each rank has its own portal color ([`GatesConfig::rank_colors`]) and shows as text
//!   ("Rank C gate") while this machine's character is within [`GatesConfig::rank_text_metres`].
//!   **The shown rank is not always right**: one gate in [`GatesConfig::misjudge_one_in`] (the GDD's
//!   placeholder 1 in 10) is really one rank stronger than shown (an E gate is always right). The true
//!   rank stays on the server ([`GateLife`]); the slot's area rules carry its strength (tier).
//! - **Clearing**: a dungeon is cleared when its boss dies (the contract's `BossDefeated`, from
//!   `monsters`). The gate is marked cleared, everyone in the dungeon is told (an announcement), and it
//!   closes [`GatesConfig::close_after_clear_seconds`] later (the GDD's 10 min; never later than its
//!   lifetime). The extraction portal near the boss is `extraction_portals`' (same message).
//! - **Lifetime**: a gate whose boss is not defeated closes after [`GatesConfig::lifetime_seconds`]
//!   (the GDD's 2 h).
//! - **Closing**: every character still in the dungeon (lingering bodies too) is sent to the city's
//!   arrival point with everything it carries (nothing moves: like an extraction), the gate leaves and
//!   the contract's `DungeonReset` tells the other modules to put the dungeon back as new for the next
//!   gate.
//! - **Closed dungeons** (decided 2026-12-02, the load run): the contract's `ClosedDungeons` lists
//!   every slot with no open gate (published in `GameplaySystems::Drops`); nothing lives there
//!   (`monsters` spawns no monster), since nobody can reach it. A gate opening fills its dungeon.
//!
//! Commands: `gates.open <dungeon> <spot> [shown rank]` and `gates.close <dungeon>` (where the game is
//! decided: scripts and the server), `gates.spawn_now` (the next spawn check in this tick),
//! `assert.gates <count>` (gates this machine sees), `assert.gate <dungeon> <open|cleared|closed>`,
//! `assert.gate_rank_text <text...|none>` (this machine's rank text).

mod commands;
mod life;
mod looks;

use bevy::prelude::*;
use retreat_engine_api::{AppCommandExt, AppHudExt, HudAnchor, HudKind, HudWidget};
use retreat_gameplay_api::{AreaId, GameplaySystems, GateRank, add_gameplay_contract};

pub use life::{GateLife, closed_slots, gate_entity_name};

/// A dungeon a gate can lead to (game data): an area of the map and its true rank.
#[derive(Debug, Clone, PartialEq)]
pub struct GateSlot {
    pub dungeon: AreaId,
    pub rank: GateRank,
}

/// A public place of the city where a gate may appear (game data).
#[derive(Debug, Clone, PartialEq)]
pub struct GateSpot {
    /// Unique; lowercase, digits and `_`.
    pub name: String,
    /// Where the gate stands (feet height).
    pub feet: Vec3,
}

/// Gate data and placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct GatesConfig {
    pub slots: Vec<GateSlot>,
    pub spots: Vec<GateSpot>,
    /// How often a gate may appear (the GDD's 5 min).
    pub spawn_every_seconds: f32,
    /// A gate opened as soon as the map is loaded: (dungeon, spot), shown at its true rank. `None`:
    /// the first gate comes after `spawn_every_seconds`.
    pub first_gate: Option<(String, String)>,
    /// How long a gate whose boss is not defeated stays open (the GDD's 2 h).
    pub lifetime_seconds: f32,
    /// How long a gate stays open after its boss is defeated (the GDD's 10 min).
    pub close_after_clear_seconds: f32,
    /// One gate in this many shows one rank weaker than it is (the GDD's placeholder 10; 0: never).
    pub misjudge_one_in: u32,
    /// How near a character's feet must be to enter (horizontal metres).
    pub reach: f32,
    /// The rank shows as text while this machine's character is this near (metres).
    pub rank_text_metres: f32,
    /// How long the "boss defeated" announcement shows in the dungeon.
    pub announcement_seconds: f32,
    /// The portal color of each rank, E first (sRGB; the GDD's placeholders: grey, green, blue,
    /// purple, orange, red).
    pub rank_colors: [[f32; 3]; 6],
}

impl Default for GatesConfig {
    fn default() -> Self {
        Self {
            slots: Vec::new(),
            spots: Vec::new(),
            spawn_every_seconds: 300.0,
            first_gate: None,
            lifetime_seconds: 7200.0,
            close_after_clear_seconds: 600.0,
            misjudge_one_in: 10,
            reach: 2.0,
            rank_text_metres: 8.0,
            announcement_seconds: 20.0,
            rank_colors: [
                [0.6, 0.6, 0.62],
                [0.2, 0.85, 0.3],
                [0.2, 0.45, 1.0],
                [0.65, 0.25, 0.95],
                [1.0, 0.55, 0.1],
                [1.0, 0.12, 0.1],
            ],
        }
    }
}

impl GatesConfig {
    /// The slot of `dungeon`.
    pub fn slot(&self, dungeon: &str) -> Option<&GateSlot> {
        self.slots.iter().find(|slot| slot.dungeon.0 == dungeon)
    }

    /// The spot called `name`.
    pub fn spot(&self, name: &str) -> Option<&GateSpot> {
        self.spots.iter().find(|spot| spot.name == name)
    }

    /// The portal color of `rank`.
    pub fn color(&self, rank: GateRank) -> Color {
        let [r, g, b] = self.rank_colors[rank.index()];
        Color::srgb(r, g, b)
    }

    /// Every problem of the data (empty when valid), each saying what to fix.
    pub fn problems(&self) -> Vec<String> {
        let mut problems = Vec::new();
        for (index, slot) in self.slots.iter().enumerate() {
            if self.slots[..index]
                .iter()
                .any(|other| other.dungeon == slot.dungeon)
            {
                problems.push(format!(
                    "dungeon `{}` is listed twice in GatesConfig::slots",
                    slot.dungeon.0
                ));
            }
        }
        for (index, spot) in self.spots.iter().enumerate() {
            if self.spots[..index]
                .iter()
                .any(|other| other.name == spot.name)
            {
                problems.push(format!(
                    "gate spot `{}` is listed twice in GatesConfig::spots",
                    spot.name
                ));
            }
        }
        for (name, value) in [
            ("spawn_every_seconds", self.spawn_every_seconds),
            ("lifetime_seconds", self.lifetime_seconds),
            ("close_after_clear_seconds", self.close_after_clear_seconds),
            ("reach", self.reach),
            ("rank_text_metres", self.rank_text_metres),
            ("announcement_seconds", self.announcement_seconds),
        ] {
            if !(value.is_finite() && value > 0.0) {
                problems.push(format!(
                    "GatesConfig::{name} must be more than 0, got {value}"
                ));
            }
        }
        if let Some((dungeon, spot)) = &self.first_gate {
            if self.slot(dungeon).is_none() {
                problems.push(format!(
                    "GatesConfig::first_gate names dungeon `{dungeon}`, which is not in `slots`"
                ));
            }
            if self.spot(spot).is_none() {
                problems.push(format!(
                    "GatesConfig::first_gate names spot `{spot}`, which is not in `spots`"
                ));
            }
        }
        problems
    }
}

/// The rank a gate of `true_rank` shows: one weaker when it is misjudged (an E gate cannot be).
/// Pure.
pub fn shown_rank(true_rank: GateRank, misjudged: bool) -> GateRank {
    if misjudged {
        true_rank.weaker().unwrap_or(true_rank)
    } else {
        true_rank
    }
}

/// The text a character near a gate reads (short: it must fit the HUD's text box). Pure.
pub fn rank_text(shown: GateRank, cleared: bool) -> String {
    if cleared {
        format!("Rank {} gate (cleared)", shown.letter())
    } else {
        format!("Rank {} gate", shown.letter())
    }
}

pub(crate) const RANK_WIDGET: &str = "gate_rank_text";

/// Adds gates. Insert a [`GatesConfig`] (with slots and spots) first.
pub struct GatesModulePlugin;

impl Plugin for GatesModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<GatesConfig>();
        let problems = app.world().resource::<GatesConfig>().problems();
        if !problems.is_empty() {
            panic!("invalid GatesConfig:\n{}", problems.join("\n"));
        }
        // Until the first tick publishes it: no gate is open, so every slot is closed (nothing may
        // spawn in a slot before its gate opens).
        let closed = closed_slots(&app.world().resource::<GatesConfig>().slots, &[]);
        app.world_mut()
            .insert_resource(retreat_gameplay_api::ClosedDungeons(closed));
        app.init_resource::<life::GateClock>()
            .register_command(
                "gates.open",
                "gates.open <dungeon> <spot> [shown rank]",
                commands::open_command,
            )
            .register_command(
                "gates.close",
                "gates.close <dungeon>",
                commands::close_command,
            )
            .register_command(
                "gates.spawn_now",
                "gates.spawn_now",
                commands::spawn_now_command,
            )
            .register_command(
                "assert.gates",
                "assert.gates <count>",
                commands::assert_count,
            )
            .register_command(
                "assert.gate",
                "assert.gate <dungeon> <open|cleared|closed>",
                commands::assert_gate,
            )
            .register_command(
                "assert.gate_rank_text",
                "assert.gate_rank_text <text...|none>",
                commands::assert_rank_text,
            )
            .register_hud_widget(HudWidget {
                id: RANK_WIDGET,
                anchor: HudAnchor::TopCenter,
                kind: HudKind::Text { font_size: 20.0 },
                visible: false,
            })
            .add_systems(FixedUpdate, (life::run_gates.in_set(GameplaySystems::Act),))
            .add_systems(
                FixedUpdate,
                (
                    life::clear_on_boss,
                    life::age_announcements,
                    life::publish_closed_dungeons,
                )
                    .chain()
                    .in_set(GameplaySystems::Drops),
            )
            .add_systems(Update, (looks::dress_gates, looks::show_rank_text));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_misjudged_gate_shows_one_rank_weaker_except_e() {
        assert_eq!(shown_rank(GateRank::C, false), GateRank::C);
        assert_eq!(shown_rank(GateRank::C, true), GateRank::D);
        assert_eq!(shown_rank(GateRank::S, true), GateRank::A);
        assert_eq!(shown_rank(GateRank::E, true), GateRank::E);
    }

    #[test]
    fn the_rank_text_names_the_shown_rank_and_a_clear() {
        assert_eq!(rank_text(GateRank::B, false), "Rank B gate");
        assert_eq!(rank_text(GateRank::E, true), "Rank E gate (cleared)");
    }

    #[test]
    fn the_default_colors_differ_per_rank() {
        let config = GatesConfig::default();
        for (index, color) in config.rank_colors.iter().enumerate() {
            assert!(!config.rank_colors[..index].contains(color));
        }
    }

    #[test]
    fn problems_name_duplicates_and_a_first_gate_outside_the_data() {
        let slot = GateSlot {
            dungeon: AreaId("d".to_string()),
            rank: GateRank::E,
        };
        let config = GatesConfig {
            slots: vec![slot.clone(), slot],
            first_gate: Some(("x".to_string(), "y".to_string())),
            ..GatesConfig::default()
        };
        let problems = config.problems().join("\n");
        assert!(
            problems.contains("dungeon `d` is listed twice"),
            "{problems}"
        );
        assert!(problems.contains("dungeon `x`"), "{problems}");
        assert!(problems.contains("spot `y`"), "{problems}");
        assert!(GatesConfig::default().problems().is_empty());
    }
}
