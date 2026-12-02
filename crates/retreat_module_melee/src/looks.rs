//! How swings look, the readout and the crosshair. Render only.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_combat_kit::{is_alive, local_body, set_readout};
use retreat_engine_api::{
    EffectTime, NetReplaying, RetiredEntity, UiHud, VisualEffect, VisualEffects, arc_directions,
};
use retreat_gameplay_api::Guard;

use crate::commands::melee_weapon;
use crate::state::MeleeState;

/// The HUD widget of this machine's weapon and guard.
pub const COMBAT_WIDGET: &str = "hud_6_combat";
/// The crosshair while a melee weapon (or nothing) is held.
pub const CROSSHAIR_WIDGET: &str = "melee_crosshair";

const SWING_COLOR: Color = Color::srgb(1.0, 0.95, 0.8);
/// Points of light along a swing's arc.
const SWING_POINTS: u32 = 5;

/// Shows the swing that landed as `state.landed` of entity `name` once per machine (ids repeat in
/// replays).
pub(crate) fn play_swing(world: &mut World, name: &str, state: &MeleeState, time: EffectTime) {
    let directions = arc_directions(
        state.last_direction,
        Vec3::Y,
        state.last_arc_degrees,
        SWING_POINTS,
    );
    let mut effects = world.resource_mut::<VisualEffects>();
    for (index, direction) in directions.into_iter().enumerate() {
        effects.play(VisualEffect {
            id: format!("swing/{name}/{}/{index}", state.landed),
            position: state.last_origin + direction * state.last_reach * 0.8,
            radius: 0.12,
            color: SWING_COLOR,
            glow: 1.5,
            ticks: 8,
            time,
        });
    }
}

/// Other characters' swings, when their landed count rises (the first sight is silent: it may be
/// old).
pub(crate) fn show_other_swings(world: &mut World, mut seen: Local<BTreeMap<String, u32>>) {
    if world.resource::<NetReplaying>().0 {
        return;
    }
    let own = local_body(world);
    let mut query = world.query_filtered::<(Entity, &Name, &MeleeState), Without<RetiredEntity>>();
    let others: Vec<(String, MeleeState)> = query
        .iter(world)
        .filter(|(entity, ..)| Some(*entity) != own)
        .map(|(_, name, state)| (name.to_string(), *state))
        .collect();
    for (name, state) in others {
        let before = seen.insert(name.clone(), state.landed);
        if before.is_some_and(|before| state.landed > before) {
            play_swing(world, &name, &state, EffectTime::RemoteView);
        }
    }
}

/// "Iron sword (one-handed)   Shield up" and the crosshair, for this machine's character.
pub(crate) fn show_readout(world: &mut World) {
    let body = local_body(world).filter(|body| is_alive(world, *body));
    let weapon = body.and_then(|body| melee_weapon(world, body));
    let raised = body
        .and_then(|body| world.get::<Guard>(body))
        .is_some_and(|guard| guard.raised);
    let line = weapon.as_ref().map(|weapon| {
        let guard = if raised { "   Shield up" } else { "" };
        (
            format!(
                "{} ({}){guard}",
                weapon.name,
                weapon.profile.style.label().to_lowercase()
            ),
            Color::srgb(0.9, 0.9, 0.75),
        )
    });
    let mut hud = world.resource_mut::<UiHud>();
    set_readout(&mut hud, COMBAT_WIDGET, line);
    let crosshair = weapon.is_some();
    if hud
        .widget(CROSSHAIR_WIDGET)
        .is_some_and(|state| state.visible)
        != crosshair
    {
        hud.set_visible(CROSSHAIR_WIDGET, crosshair)
            .expect("registered");
    }
}
