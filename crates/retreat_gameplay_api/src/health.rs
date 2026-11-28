//! Hit points. Whole numbers, so every machine computes the same result.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

/// A character's hit points. `current == 0` is the one definition of "dead": there is no separate
/// dead flag.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct Health {
    current: u32,
    max: u32,
}

impl NetState for Health {
    const ID: &'static str = "gameplay.health";
}

/// What one [`Health::apply_damage`] did.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DamageOutcome {
    /// Hit points actually removed (never more than were left).
    pub applied: u32,
    /// True only for the damage that took the last hit point.
    pub killed: bool,
}

impl Health {
    /// Full health. `max` is raised to 1 if 0, so a new character is never born dead.
    pub fn full(max: u32) -> Self {
        let max = max.max(1);
        Self { current: max, max }
    }

    pub fn current(&self) -> u32 {
        self.current
    }

    pub fn max(&self) -> u32 {
        self.max
    }

    pub fn is_alive(&self) -> bool {
        self.current > 0
    }

    /// Removes up to `amount` hit points. Damage to the dead does nothing.
    pub fn apply_damage(&mut self, amount: u32) -> DamageOutcome {
        let applied = amount.min(self.current);
        self.current -= applied;
        DamageOutcome {
            applied,
            killed: applied > 0 && self.current == 0,
        }
    }

    /// Restores up to `amount` hit points of the living; returns how many came back. The dead stay
    /// dead.
    pub fn heal(&mut self, amount: u32) -> u32 {
        if !self.is_alive() {
            return 0;
        }
        let healed = amount.min(self.max - self.current);
        self.current += healed;
        healed
    }

    /// Back to full health (respawn, match restart).
    pub fn restore(&mut self) {
        self.current = self.max;
    }

    /// A new maximum (at least 1): the living keep their distance to the top (a character that
    /// grows stronger does not lose hit points), never below 1; the dead stay dead.
    pub fn set_max(&mut self, max: u32) {
        let max = max.max(1);
        if self.is_alive() {
            let missing = self.max - self.current;
            self.current = max.saturating_sub(missing).max(1);
        }
        self.max = max;
    }
}

/// On a dead player: ticks until it respawns. Owned by the health module.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct RespawnTimer {
    pub ticks_left: u32,
}

impl NetState for RespawnTimer {
    const ID: &'static str = "gameplay.respawn";
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_new_maximum_keeps_the_missing_points() {
        let mut health = Health::full(100);
        health.apply_damage(30);
        health.set_max(150);
        assert_eq!((health.current(), health.max()), (120, 150));
        health.set_max(20);
        assert_eq!((health.current(), health.max()), (1, 20));
        health.apply_damage(5);
        health.set_max(80);
        assert!(!health.is_alive());
    }
}
