//! Monsters (crawler plan phase 3; decided with the user: monsters respawn at different rates per
//! type, loot replenishes, killing monsters gives experience). Everything a monster does is
//! decided where the game is decided; clients only see it.
//!
//! **Data.** The game's [`MonstersConfig::kinds`] (placeholder kinds in the testbed): health, speed,
//! how near it notices players, how far from home it chases (leash), its attack (damage, reach,
//! arc, wind-up, recovery), respawn time, experience, loot table and item level, looks. The map
//! says where they live: the contract's `MonsterSpots` (spot name, kind, place).
//!
//! **Life.** Each spot has one monster at a time: an upright character body `monster_<spot>_<n>`
//! (numbered per life; a removed body keeps its name for the engine's rollback window) with the
//! contract's `Health`, `CombatFaction::Monster`, `LookAngles` and the engine's `NetServerDriven`
//! (clients never predict it), plus [`Monster`] (shared: kind, spot, what it is doing). On its
//! `CombatantDied` (`GameplaySystems::Rewards`): the kind's experience is split among the
//! players who hurt it, by the damage each dealt (decided with the user 2026-11-28; the pure
//! [`split_xp`]; damage counts from its last return home); the loot table is rolled
//! at the kind's item level into a ground pile `loot_drop_<spot>_<n>` (contract `LootPile`, taken
//! by the `world_loot` module), which goes when empty or after [`MonstersConfig::drop_seconds`];
//! the body is removed and the spot waits the kind's respawn time.
//!
//! **Behaviour** (pure [`decide`] per tick, then movement): `Idle` at home; it notices the nearest
//! living player within its notice radius in the same area and **chases** it along a path on the
//! map's navigation grid (the engine's `NavGrid`, built once per area from the fixed boxes; a
//! straight line when no path is found). In reach it **winds up** (shared, so players see the
//! telegraph and can dodge or block), then swings an arc that hurts what it touches (the combat
//! kit's swing, judged by health: guards block it) and **recovers**. Beyond its leash, or with no
//! one to chase, it **returns** home and is healed on arrival.
//!
//! **Strength** (GDD section 3: a gate's rank sets its monsters' strength): a monster's health,
//! damage and experience are its kind's times [`tier_strength`] of the area its spot is in
//! ([`MonstersConfig::strength_per_tier`]; 1 by default: no change).
//!
//! **Bosses and resets** (GDD section 3): a kind flagged [`MonsterKind::boss`] writes the contract's
//! `BossDefeated` when it dies and its spot waits until the dungeon is reset. On the contract's
//! `DungeonReset` (`GameplaySystems::Drops`) every monster of that area leaves, its drops go, and
//! every spot there (the boss's too) has a fresh monster in the next tick, unless the area is in the
//! contract's `ClosedDungeons` (a dungeon with no gate open: nothing spawns there until it opens).
//!
//! Commands (scripts and tests): `monsters.kill_all`, `monsters.respawn_now` (every waiting spot
//! now), `assert.monsters <alive>`, `assert.monsters_seen <count>` (on any machine, clients too), `assert.monster_alive <spot>`, `assert.monster_dead <spot>`,
//! `assert.monster_mode <spot> <idle|chase|windup|recover|return>`.

mod brain;
mod commands;
mod life;
mod looks;

use bevy::prelude::*;
use retreat_engine_api::{AppCommandExt, AppNetStateExt, NetState, VisualEffects};
use retreat_gameplay_api::{GameplaySystems, add_gameplay_contract};
use serde::{Deserialize, Serialize};

pub use brain::{Decision, Mode, Senses, decide};
pub use life::split_xp;

/// A monster's attack (game data).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterAttack {
    pub damage: u32,
    pub reach: f32,
    pub arc_degrees: f32,
    /// The telegraph before the swing lands.
    pub windup_seconds: f32,
    /// Standing still after a swing.
    pub recover_seconds: f32,
}

/// A kind of monster (game data; the testbed's are placeholders).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterKind {
    /// Stable id, one word (the map's spots name it).
    pub id: String,
    pub name: String,
    pub health: u32,
    /// Metres per second.
    pub speed: f32,
    /// It notices a player this near.
    pub notice_radius: f32,
    /// It gives up a chase this far from home.
    pub leash_radius: f32,
    pub attack: MonsterAttack,
    pub respawn_seconds: f32,
    pub xp: u32,
    /// A table of the game's `LootTables` (`None`: drops nothing).
    pub loot_table: Option<String>,
    pub item_level: u32,
    /// Color (sRGB) and size (1: a character's size) of its looks.
    pub color: [f32; 3],
    pub scale: f32,
    /// A dungeon's boss (GDD section 3): its death clears the dungeon (the contract's
    /// `BossDefeated`) and it does not come back until the dungeon is reset (`DungeonReset`).
    pub boss: bool,
}

/// The model monsters are drawn with (`None` in [`MonstersConfig::model`]: a plain capsule).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterModel {
    pub path: String,
    pub scale: f32,
    /// Turn that points the model's front to -Z, radians.
    pub yaw: f32,
    pub idle_clip: String,
    pub walk_clip: String,
}

/// Monster data and placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct MonstersConfig {
    pub kinds: Vec<MonsterKind>,
    /// How long a drop lies on the ground.
    pub drop_seconds: f32,
    /// How near a player must stand to open a drop.
    pub drop_reach: f32,
    /// Side of a navigation cell.
    pub nav_cell: f32,
    pub model: Option<MonsterModel>,
    /// How much stronger each tier above 1 makes a monster (its area's `AreaRules::tier`; a gate's
    /// rank E is tier 1): health, damage and experience are multiplied by this per tier above 1
    /// ([`tier_strength`]). 1: every tier alike (the default).
    pub strength_per_tier: f32,
}

impl MonstersConfig {
    pub fn kind(&self, id: &str) -> Option<&MonsterKind> {
        self.kinds.iter().find(|kind| kind.id == id)
    }

    /// Every problem of the data (empty when valid).
    pub fn problems(&self) -> Vec<String> {
        let mut problems = Vec::new();
        for (index, kind) in self.kinds.iter().enumerate() {
            if self.kinds[..index].iter().any(|other| other.id == kind.id) {
                problems.push(format!("monster kind `{}` is listed twice", kind.id));
            }
            for (field, value) in [
                ("speed", kind.speed),
                ("notice_radius", kind.notice_radius),
                ("leash_radius", kind.leash_radius),
                ("respawn_seconds", kind.respawn_seconds),
                ("attack.reach", kind.attack.reach),
                ("scale", kind.scale),
            ] {
                if !(value.is_finite() && value > 0.0) {
                    problems.push(format!(
                        "monster kind `{}`: {field} must be more than 0, got {value}",
                        kind.id
                    ));
                }
            }
            if kind.health == 0 {
                problems.push(format!("monster kind `{}` has no health", kind.id));
            }
        }
        if !(self.strength_per_tier.is_finite() && self.strength_per_tier > 0.0) {
            problems.push(format!(
                "strength_per_tier must be more than 0, got {}",
                self.strength_per_tier
            ));
        }
        if !(self.nav_cell.is_finite() && self.nav_cell > 0.0) {
            problems.push(format!(
                "nav_cell must be more than 0, got {}",
                self.nav_cell
            ));
        }
        problems
    }
}

/// How much stronger than tier 1 a monster in an area of `tier` is: `per_tier` to the power of the
/// tiers above 1 (tier 0, the city, counts as 1). Pure.
pub fn tier_strength(per_tier: f32, tier: u32) -> f32 {
    per_tier.powi(tier.saturating_sub(1) as i32)
}

/// `amount` made `strength` times stronger, rounded, at least 1 when `amount` was. Pure.
pub fn scaled(amount: u32, strength: f32) -> u32 {
    if amount == 0 {
        return 0;
    }
    ((amount as f32 * strength).round() as u32).max(1)
}

/// The placeholder numbers with no kinds (a game adds its own).
impl Default for MonstersConfig {
    fn default() -> Self {
        Self {
            kinds: Vec::new(),
            drop_seconds: 120.0,
            drop_reach: 1.6,
            nav_cell: 0.5,
            model: None,
            strength_per_tier: 1.0,
        }
    }
}

/// On a monster (shared): what it is and what it is doing (its looks follow).
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Monster {
    pub kind: String,
    pub spot: String,
    pub mode: Mode,
    /// Swings so far: a rise shows a swing.
    pub swings: u32,
}

impl NetState for Monster {
    const ID: &'static str = "monsters.monster";
}

/// Adds monsters. Insert a [`MonstersConfig`] (with kinds) first.
pub struct MonstersModulePlugin;

impl Plugin for MonstersModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<MonstersConfig>();
        let problems = app.world().resource::<MonstersConfig>().problems();
        if !problems.is_empty() {
            panic!("invalid MonstersConfig:\n{}", problems.join("\n"));
        }
        app.init_resource::<VisualEffects>()
            .init_resource::<life::SpotLives>()
            .init_resource::<brain::AreaGrids>()
            .register_net_state::<Monster>()
            .register_command(
                "monsters.kill_all",
                "monsters.kill_all",
                commands::kill_all_command,
            )
            .register_command(
                "monsters.respawn_now",
                "monsters.respawn_now",
                commands::respawn_now_command,
            )
            .register_command(
                "assert.monsters",
                "assert.monsters <alive>",
                commands::assert_count_command,
            )
            .register_command(
                "assert.monsters_seen",
                "assert.monsters_seen <count>",
                commands::assert_seen_command,
            )
            .register_command(
                "assert.monster_alive",
                "assert.monster_alive <spot>",
                commands::assert_alive_command,
            )
            .register_command(
                "assert.monster_dead",
                "assert.monster_dead <spot>",
                commands::assert_dead_command,
            )
            .register_command(
                "assert.monster_mode",
                "assert.monster_mode <spot> <idle|chase|windup|recover|return>",
                commands::assert_mode_command,
            )
            .add_systems(
                FixedUpdate,
                (
                    (life::spawn_due, brain::think)
                        .chain()
                        .in_set(GameplaySystems::Act),
                    life::reward_deaths.in_set(GameplaySystems::Rewards),
                    (life::age_drops, life::reset_dungeons)
                        .chain()
                        .in_set(GameplaySystems::Drops),
                    looks::show_swings.after(GameplaySystems::Respawned),
                ),
            )
            .add_systems(Update, looks::dress_monsters);
    }
}
