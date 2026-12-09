//! When an attack's effect happens: at its animation's hit time (decided with the user 2026-12-01,
//! Dungeon-Crawler's rule "every hit is synced with its animation"). The attack starts at the
//! command (cost, cooldown, the animation, `ShownActions`); its damage, projectile or ability
//! effect waits [`PendingHit::ticks_left`] fixed ticks and then happens where the game is decided
//! (projectiles also predicted on the attacker's client).
//!
//! Rules every attacking module follows (`melee`, `ranged`, `abilities`):
//! - The delay is the clip's hit time scaled by the playback rate: a share of the weapon's attack
//!   time for weapons ([`AttackTiming`] fractions, rate = clip length / attack time), seconds for
//!   abilities (their clips play at rate 1). The default game data is 0: at once, as before.
//! - Cost (stamina, mana) and cooldown are spent at the start and never refunded.
//! - The aim (yaw, pitch) is the one sent with the command; the origin is where the attacker stands
//!   when the hit happens; targets are judged where they are then (lag compensation from the
//!   attacker's view tick moved on by the same delay), so a dodge out of reach or a guard raised
//!   before the hit time counts.
//! - A pending hit is cancelled (it never lands) when its attacker dies, is removed, raises a
//!   guard, or takes damage before the hit time (decided with the user 2026-12-04: any hit that
//!   takes hit points interrupts weapon attacks and abilities alike; cost and cooldown stay spent;
//!   a blocked hit takes none). Each attacking module reads `HitApplied` in
//!   `GameplaySystems::Rewards`, so a hit due in the very tick of the damage still lands. The
//!   character's hit reaction replaces the attack's animation, and while it lasts (`HitStun`, the
//!   user's rule 2026-12-09) no attack, guard or ability starts and the character cannot move.

use bevy::prelude::*;
use retreat_engine_api::{NetCommandSender, NetInputTick};
use serde::{Deserialize, Serialize};
use std::time::Duration;

use crate::{AbilityLook, WeaponStyle, ticks_from_seconds};

/// The game's hit times (resource; the default is 0 everywhere: effects happen at the command).
#[derive(Resource, Debug, Clone, Copy, PartialEq, Default)]
pub struct AttackTiming {
    /// Share (0 to 1) of the attack time after which the hit lands, per weapon kind.
    pub bare_hands: f32,
    pub one_handed: f32,
    pub two_handed: f32,
    pub bow: f32,
    pub staff: f32,
    /// Seconds after an ability starts until its effect, by how it looks.
    pub cast_seconds: f32,
    pub buff_seconds: f32,
}

impl AttackTiming {
    /// The share of the attack time for a weapon style (`None`: bare hands).
    pub fn fraction(&self, style: Option<WeaponStyle>) -> f32 {
        match style {
            None => self.bare_hands,
            Some(WeaponStyle::OneHanded) => self.one_handed,
            Some(WeaponStyle::TwoHanded) => self.two_handed,
            Some(WeaponStyle::Bow) => self.bow,
            Some(WeaponStyle::Staff) => self.staff,
        }
    }

    /// Ticks from the start of an attack of `style` lasting `attack_seconds` to its hit.
    pub fn weapon_delay_ticks(
        &self,
        style: Option<WeaponStyle>,
        attack_seconds: f32,
        tick: Duration,
    ) -> u32 {
        ticks_from_seconds(self.fraction(style) * attack_seconds, tick)
    }

    /// Ticks from the start of an ability that looks like `look` to its effect.
    pub fn ability_delay_ticks(&self, look: AbilityLook, tick: Duration) -> u32 {
        let seconds = match look {
            AbilityLook::Cast => self.cast_seconds,
            AbilityLook::Buff => self.buff_seconds,
        };
        ticks_from_seconds(seconds, tick)
    }

    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, share) in [
            ("bare_hands", self.bare_hands),
            ("one_handed", self.one_handed),
            ("two_handed", self.two_handed),
            ("bow", self.bow),
            ("staff", self.staff),
        ] {
            if !(share.is_finite() && (0.0..1.0).contains(&share)) {
                return Err(format!(
                    "AttackTiming::{field} must be a share from 0 to below 1 of the attack time, got {share}"
                ));
            }
        }
        for (field, seconds) in [
            ("cast_seconds", self.cast_seconds),
            ("buff_seconds", self.buff_seconds),
        ] {
            if !(seconds.is_finite() && seconds >= 0.0) {
                return Err(format!(
                    "AttackTiming::{field} must be 0 or more seconds, got {seconds}"
                ));
            }
        }
        Ok(())
    }
}

/// An attack waiting for its hit time (inside an attacking module's shared state, so it is rolled
/// back and replicated with it).
#[derive(Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct PendingHit {
    /// Ticks left until the hit (it lands in the tick this is 0).
    pub ticks_left: u32,
    /// The whole delay, for the view tick and the spawn name.
    pub delay_ticks: u32,
    pub yaw: f32,
    pub pitch: f32,
    /// The attacker's view tick sent with the command (0: the present).
    pub view_tick: f64,
    /// The input tick of the command (`None` outside a player's input).
    pub input_tick: Option<u64>,
    /// The player who sent it (`None` in a game without a network or a server script).
    pub owner: Option<u32>,
}

impl PendingHit {
    /// A hit `delay_ticks` after the command being run now (reads the engine's input tick and
    /// sender).
    pub fn starting_now(
        world: &World,
        delay_ticks: u32,
        yaw: f32,
        pitch: f32,
        view_tick: f64,
    ) -> Self {
        Self {
            ticks_left: delay_ticks,
            delay_ticks,
            yaw,
            pitch,
            view_tick,
            input_tick: world
                .get_resource::<NetInputTick>()
                .and_then(NetInputTick::current),
            owner: world.get_resource::<NetCommandSender>().and_then(|s| s.0),
        }
    }

    /// One fixed tick passes: `true` when the hit lands in this tick.
    pub fn tick(&mut self) -> bool {
        if self.ticks_left == 0 {
            return true;
        }
        self.ticks_left -= 1;
        false
    }

    /// The view tick to judge the hit at: the attacker's view moved on by the delay (the present
    /// stays the present).
    pub fn hit_view_tick(&self) -> f64 {
        if self.view_tick <= 0.0 {
            0.0
        } else {
            self.view_tick + f64::from(self.delay_ticks)
        }
    }
}

/// Runs `make` as if the attack's command were running at its hit time: the sender is its owner
/// and the input tick is the command's input tick plus the delay, so a projectile made with
/// `spawn_predicted` gets the same name on the attacker's client and on the server.
pub fn as_hit_input<T>(
    world: &mut World,
    hit: &PendingHit,
    make: impl FnOnce(&mut World) -> T,
) -> T {
    let sender_before = world.get_resource::<NetCommandSender>().and_then(|s| s.0);
    let tick_before = world
        .get_resource::<NetInputTick>()
        .and_then(NetInputTick::current);
    world.insert_resource(NetCommandSender(hit.owner));
    world
        .get_resource_or_insert_with(NetInputTick::default)
        .begin(hit.input_tick.map(|tick| tick + u64::from(hit.delay_ticks)));
    let made = make(world);
    world.insert_resource(NetCommandSender(sender_before));
    world.resource_mut::<NetInputTick>().begin(tick_before);
    made
}

#[cfg(test)]
mod tests {
    use super::*;

    const TICK: Duration = Duration::from_micros(15_625);

    #[test]
    fn the_delay_is_the_hit_share_of_the_attack_time_in_ticks() {
        let timing = AttackTiming {
            one_handed: 0.353,
            two_handed: 0.45,
            cast_seconds: 0.35,
            ..default()
        };
        // 0.353 x 0.55 s = 0.194 s = 12.4 ticks: 13.
        assert_eq!(
            timing.weapon_delay_ticks(Some(WeaponStyle::OneHanded), 0.55, TICK),
            13
        );
        assert_eq!(
            timing.weapon_delay_ticks(Some(WeaponStyle::TwoHanded), 1.0, TICK),
            29
        );
        assert_eq!(timing.ability_delay_ticks(AbilityLook::Cast, TICK), 23);
        assert_eq!(
            AttackTiming::default().weapon_delay_ticks(None, 0.6, TICK),
            0
        );
        assert!(
            AttackTiming {
                bow: 1.0,
                ..default()
            }
            .validate()
            .is_err()
        );
    }

    #[test]
    fn a_pending_hit_lands_after_its_delay_and_moves_the_view_on() {
        let mut hit = PendingHit {
            ticks_left: 2,
            delay_ticks: 2,
            yaw: 0.0,
            pitch: 0.0,
            view_tick: 100.0,
            input_tick: Some(7),
            owner: Some(3),
        };
        assert!(!hit.tick());
        assert!(!hit.tick());
        assert!(hit.tick());
        assert_eq!(hit.hit_view_tick(), 102.0);
        assert_eq!(
            PendingHit {
                view_tick: 0.0,
                ..hit
            }
            .hit_view_tick(),
            0.0
        );
    }

    #[test]
    fn a_hit_runs_as_the_owners_input_at_its_hit_tick() {
        let mut world = World::new();
        world.insert_resource(NetCommandSender(None));
        let hit = PendingHit {
            ticks_left: 0,
            delay_ticks: 5,
            yaw: 0.0,
            pitch: 0.0,
            view_tick: 0.0,
            input_tick: Some(40),
            owner: Some(2),
        };
        let seen = as_hit_input(&mut world, &hit, |world| {
            (
                world.resource::<NetCommandSender>().0,
                world.resource::<NetInputTick>().current(),
            )
        });
        assert_eq!(seen, (Some(2), Some(45)));
        assert_eq!(world.resource::<NetCommandSender>().0, None);
        assert_eq!(world.resource::<NetInputTick>().current(), None);
    }
}
