//! This machine's attack and block buttons, turned into command lines.

use bevy::prelude::*;
use retreat_combat_kit::{PressMemory, aim_from_view, is_alive, local_body, view_tick_for};
use retreat_engine_api::{CursorCapture, InputActions, NetInputQueue, NetReplaying};
use retreat_gameplay_api::{Guard, MILLI, Vitals, holds_shield, issue};

use crate::commands::melee_weapon;
use crate::state::MeleeState;

#[derive(Default)]
pub(crate) struct InputMemory {
    attack: PressMemory,
    /// The guard state last asked for and not yet seen.
    guard_asked: Option<bool>,
}

pub(crate) fn send_input(world: &mut World, mut memory: Local<InputMemory>) {
    // A replay runs the recorded inputs; this tick's buttons are not new.
    if world.resource::<NetReplaying>().0 {
        return;
    }
    let cursor_wanted = world
        .get_resource::<CursorCapture>()
        .is_some_and(|cursor| cursor.wanted);
    let actions = world.resource::<InputActions>();
    let attack_down = actions.is_held("melee_attack");
    let block_down = actions.is_held("melee_block");
    let (attack_held, _) = memory.attack.update(attack_down, cursor_wanted);
    let Some(body) = local_body(world) else {
        memory.guard_asked = None;
        return;
    };
    if !is_alive(world, body) {
        return;
    }
    let Some(weapon) = melee_weapon(world, body) else {
        return;
    };
    let raised = world.get::<Guard>(body).is_some_and(|guard| guard.raised);
    let want_guard = block_down && cursor_wanted && holds_shield(world, body);
    if want_guard == raised {
        memory.guard_asked = None;
    } else if memory.guard_asked != Some(want_guard) {
        memory.guard_asked = Some(want_guard);
        issue(world, format!("melee.guard {}", u8::from(want_guard)));
    }
    if !attack_held || raised || want_guard {
        return;
    }
    let Some(state) = world.get::<MeleeState>(body).copied() else {
        return;
    };
    // A queued line runs at the start of the next tick, after this tick's timers.
    let ticks_until_run = u32::from(world.resource::<NetInputQueue>().accepting);
    if state.cooldown_ticks > ticks_until_run {
        return;
    }
    if world
        .get::<Vitals>(body)
        .is_some_and(|vitals| vitals.stamina_milli < weapon.profile.cost * MILLI)
    {
        return;
    }
    let from = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let view_tick = view_tick_for(world, body);
    let Some(aim) = aim_from_view(world, body, from, weapon.profile.reach, view_tick) else {
        return;
    };
    issue(
        world,
        format!("melee.swing {} {} {view_tick}", aim.yaw, aim.pitch),
    );
}
