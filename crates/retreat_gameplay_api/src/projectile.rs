//! Crawler projectiles (phase 3): arrows, staff bolts, spell bolts and a monster's spit. Three
//! modules shoot them (`ranged`, `abilities`, `monsters`); each flies only its own
//! ([`ProjectileSource`]) with the combat kit's shared flight, so the rules are the same.
//!
//! A projectile is a bodyless entity made with the engine's `spawn_predicted` (the shooter's
//! client shows it at once) with a [`Projectile`] and a `NetPose`. It flies straight, meets bodies
//! as they are now (not rewound), hits what it meets first and stays a few ticks after its end so
//! every client hears of it.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::{HitKind, PlayerId};

/// The module that flies a projectile.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum ProjectileSource {
    Ranged,
    Ability,
    /// A ranged monster's attack (`monsters`, 2026-12-04: the cave spider's Venom Spit).
    Monster,
}

/// How a projectile is drawn.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum ProjectileLook {
    Arrow,
    Bolt,
    /// A monster's thrown glob (its own colour and size come from the monster's data).
    Spit,
}

/// A projectile in flight (shared).
#[derive(Component, Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct Projectile {
    pub source: ProjectileSource,
    pub look: ProjectileLook,
    /// The entity name of who shot it (never hit by its own shot).
    pub shooter: String,
    /// The shooter's player, if a player shot it (whose machine draws it in the present).
    pub player: Option<PlayerId>,
    /// Metres per second, along the flight.
    pub velocity: Vec3,
    pub radius: f32,
    /// Hit points on a hit, already scaled by the shooter's power.
    pub damage: u32,
    pub kind: HitKind,
    /// Metres it may still fly.
    pub range_left: f32,
    /// Ticks since it hit or ran out (0 while flying).
    pub ended: u32,
}

impl NetState for Projectile {
    const ID: &'static str = "gameplay.projectile";
}
