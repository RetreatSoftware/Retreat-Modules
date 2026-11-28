//! Slow, capped recovery (decided with the user 2026-11-28): after damage, a player gets back only
//! [`crate::CrawlerHealthConfig::recovery_percent`] of the hit points it lost, slowly
//! ([`crate::CrawlerHealthConfig::recovery_per_second`]), then it stops; the rest needs healing
//! (abilities, later consumables).

use bevy::prelude::*;
use retreat_engine_api::{NetState, RetiredEntity};
use retreat_gameplay_api::{Health, MILLI};
use serde::{Deserialize, Serialize};

use crate::CrawlerHealthConfig;

/// On a player's body (shared, so every machine recovers the same): thousandths of hit points
/// still to come back, and the thousandths collected towards the next whole point.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct HealthRecovery {
    pub pool_milli: u32,
    pub carry_milli: u32,
}

impl NetState for HealthRecovery {
    const ID: &'static str = "crawler_health.recovery";
}

impl HealthRecovery {
    /// Adds the share of `lost` hit points that will come back (pure).
    pub fn after_damage(&mut self, lost: u32, percent: u32) {
        self.pool_milli = self
            .pool_milli
            .saturating_add(lost.saturating_mul(MILLI) / 100 * percent.min(100));
    }

    /// One tick (pure): moves up to `rate_milli` from the pool towards the next point and returns
    /// the whole points to heal. A full or dead character recovers nothing and its pool empties.
    pub fn tick(&mut self, health: &Health, rate_milli: u32) -> u32 {
        if !health.is_alive() || health.current() >= health.max() {
            *self = HealthRecovery::default();
            return 0;
        }
        let step = rate_milli.min(self.pool_milli);
        self.pool_milli -= step;
        self.carry_milli += step;
        let points = self.carry_milli / MILLI;
        self.carry_milli %= MILLI;
        points
    }
}

/// Every player with a pool recovers a little each tick.
pub(crate) fn recover(
    mut bodies: Query<(&mut Health, &mut HealthRecovery), Without<RetiredEntity>>,
    config: Res<CrawlerHealthConfig>,
    time: Res<Time<Fixed>>,
) {
    let rate =
        (config.recovery_per_second * MILLI as f32 * time.timestep().as_secs_f32()).round() as u32;
    for (mut health, mut recovery) in &mut bodies {
        let mut next = *recovery;
        let points = next.tick(&health, rate);
        recovery.set_if_neq(next);
        if points > 0 {
            let mut healed = *health;
            healed.heal(points);
            health.set_if_neq(healed);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_the_share_of_the_loss_comes_back_slowly_then_it_stops() {
        let mut health = Health::full(100);
        health.apply_damage(50);
        let mut recovery = HealthRecovery::default();
        recovery.after_damage(50, 30);
        assert_eq!(recovery.pool_milli, 15_000);
        let mut healed = 0;
        for _ in 0..10_000 {
            let points = recovery.tick(&health, 250);
            health.heal(points);
            healed += points;
        }
        assert_eq!(healed, 15);
        assert_eq!(health.current(), 65);
        assert_eq!(recovery.pool_milli, 0);
    }
}
