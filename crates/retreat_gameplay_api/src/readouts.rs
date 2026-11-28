//! Which facts a HUD module draws itself (crawler phase 4), so the modules that own a fact's plain
//! text readout leave it out instead of showing it twice. One source of truth: the HUD module adds
//! the facts it draws to [`ReadoutsCovered`] when it is added; each readout's module asks
//! [`readout_covered`] before showing its line. Without a HUD module nothing is covered and every
//! readout shows (decided 2026-11-28: the phase 3 readouts took the room the item windows need once
//! the HUD bars existed, and repeated them).

use bevy::prelude::*;

/// A fact a readout shows.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ReadoutFact {
    /// Hit points (`crawler_health`).
    Health,
    /// Stamina and mana (`vitals`).
    Vitals,
    /// Level and experience (`progression`).
    Progress,
    /// The ability keys and cooldowns (`abilities`).
    Abilities,
}

/// The facts a HUD module draws (a resource; empty: none).
#[derive(Resource, Debug, Clone, Default, PartialEq, Eq)]
pub struct ReadoutsCovered(pub Vec<ReadoutFact>);

impl ReadoutsCovered {
    pub fn covers(&self, fact: ReadoutFact) -> bool {
        self.0.contains(&fact)
    }
}

/// Whether a HUD module draws `fact`, so its plain readout stays hidden.
pub fn readout_covered(world: &World, fact: ReadoutFact) -> bool {
    world
        .get_resource::<ReadoutsCovered>()
        .is_some_and(|covered| covered.covers(fact))
}
