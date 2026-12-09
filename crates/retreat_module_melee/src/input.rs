//! This machine's attack and block buttons, turned into command lines.

use bevy::prelude::*;
use retreat_combat_kit::{
    PressMemory, aim_from_view, is_alive, is_hit_stunned, local_body, view_tick_for,
};
use retreat_engine_api::{CursorCapture, InputActions, NetInputQueue, NetReplaying};
use retreat_gameplay_api::{Guard, MILLI, Vitals, holds_shield, issue};

use crate::combo::next_step;
use crate::commands::melee_weapon;
use crate::state::MeleeState;

#[derive(Default)]
pub(crate) struct InputMemory {
    attack: PressMemory,
    /// A press seen while no swing could start (during a combo step): it chains the next step
    /// when the chain window opens.
    attack_buffered: bool,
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
    let (attack_held, attack_pressed) = memory.attack.update(attack_down, cursor_wanted);
    memory.attack_buffered |= attack_pressed;
    let Some(body) = local_body(world) else {
        memory.guard_asked = None;
        memory.attack_buffered = false;
        return;
    };
    if !is_alive(world, body) {
        memory.attack_buffered = false;
        return;
    }
    if is_hit_stunned(world, body) {
        // Reeling from a hit: nothing is asked, and a press now does not swing after it. The
        // guard is asked for again once the stun ends (the stun dropped it).
        memory.attack_buffered = false;
        memory.guard_asked = None;
        return;
    }
    let Some(weapon) = melee_weapon(world, body) else {
        memory.attack_buffered = false;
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
    if raised || want_guard {
        memory.attack_buffered = false;
        return;
    }
    if !attack_held && !memory.attack_buffered {
        return;
    }
    let Some(state) = world.get::<MeleeState>(body).copied() else {
        return;
    };
    // A queued line runs at the start of the next tick, after this tick's timers.
    let ticks_until_run = u32::from(world.resource::<NetInputQueue>().accepting);
    let combo_then = state
        .combo
        .and_then(|running| running.advanced(ticks_until_run));
    if next_step(combo_then.as_ref()).is_none() {
        return;
    }
    if world
        .get::<Vitals>(body)
        .is_some_and(|vitals| vitals.stamina_milli < weapon.profile.cost * MILLI)
    {
        memory.attack_buffered = false;
        return;
    }
    let from = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let view_tick = view_tick_for(world, body);
    let Some(aim) = aim_from_view(world, body, from, weapon.profile.reach, view_tick) else {
        return;
    };
    memory.attack_buffered = false;
    issue(
        world,
        format!("melee.swing {} {} {view_tick}", aim.yaw, aim.pitch),
    );
}
