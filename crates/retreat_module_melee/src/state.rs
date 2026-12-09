//! A character's melee state and its timers.

use bevy::prelude::*;
use retreat_engine_api::{NetState, RemovePhysicsBody, RetiredEntity};
use retreat_gameplay_api::{
    Guard, Health, HitStun, MILLI, PendingHit, PlayerId, PlayingCharacter, Vitals, is_stunned,
    ticks_from_seconds,
};
use serde::{Deserialize, Serialize};

use crate::MeleeConfig;
use crate::combo::ComboProgress;

/// On every playing character (shared): the running combo step and the last swing.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct MeleeState {
    /// The combo step running (`None`: free to start a combo).
    pub combo: Option<ComboProgress>,
    /// Swings so far; a rise shows the swing on other machines.
    pub swings: u32,
    /// The last swing: where it went, how wide and how far.
    pub last_origin: Vec3,
    pub last_direction: Vec3,
    pub last_arc_degrees: f32,
    pub last_reach: f32,
    /// Swings whose hit time came (the arc of light shows then): equal to `swings` unless one is
    /// pending or was cancelled.
    pub landed: u32,
    /// The swing waiting for its hit time (contract `PendingHit`), with its weapon's damage.
    pub pending: Option<PendingHit>,
    pub pending_damage: u32,
}

impl NetState for MeleeState {
    const ID: &'static str = "melee.state";
    /// 2: `landed`, `pending`, `pending_damage` (hits at the animation's hit time, 2026-12-01).
    /// 3: `combo` replaces `cooldown_ticks` (the melee combo, 2026-12-08).
    const VERSION: u8 = 3;
}

type NewBodies = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<MeleeState>,
    Without<RetiredEntity>,
    Without<RemovePhysicsBody>,
);

pub(crate) fn attach_state(bodies: Query<Entity, NewBodies>, mut commands: Commands) {
    for body in &bodies {
        commands
            .entity(body)
            .insert((MeleeState::default(), Guard::default()));
    }
}

pub(crate) fn advance_timers(mut bodies: Query<&mut MeleeState, Without<RetiredEntity>>) {
    for mut state in &mut bodies {
        if let Some(running) = state.combo {
            state.combo = running.advanced(1);
        }
    }
}

type Guards = (
    &'static mut Guard,
    Option<&'static mut Vitals>,
    Option<&'static Health>,
    Option<&'static HitStun>,
);

/// A raised guard drains stamina; it drops when the stamina is gone, the character died or it
/// reels from a hit (contract `HitStun`).
pub(crate) fn drain_guards(
    mut bodies: Query<Guards, Without<RetiredEntity>>,
    config: Res<MeleeConfig>,
    time: Res<Time<Fixed>>,
) {
    let drain = (config.guard_stamina_per_second * MILLI as f32 * time.timestep().as_secs_f32())
        .round() as u32;
    let rest = ticks_from_seconds(config.stamina_rest_seconds, time.timestep());
    for (mut guard, vitals, health, stun) in &mut bodies {
        if !guard.raised {
            continue;
        }
        let dead = health.is_some_and(|health| !health.is_alive());
        let mut drop = dead || is_stunned(stun);
        if let Some(mut vitals) = vitals {
            let mut next = *vitals;
            if !next.drain_stamina(drain, rest) || next.stamina_milli == 0 {
                drop = true;
            }
            vitals.set_if_neq(next);
        }
        if drop {
            guard.raised = false;
        }
    }
}
