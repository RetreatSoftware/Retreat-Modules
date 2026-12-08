//! The readout and the crosshair. Render only.

use bevy::prelude::*;
use retreat_combat_kit::{is_alive, local_body, set_readout};
use retreat_engine_api::UiHud;
use retreat_gameplay_api::Guard;

use crate::commands::melee_weapon;

/// The HUD widget of this machine's weapon and guard.
pub const COMBAT_WIDGET: &str = "hud_6_combat";
/// The crosshair while a melee weapon (or nothing) is held.
pub const CROSSHAIR_WIDGET: &str = "melee_crosshair";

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
