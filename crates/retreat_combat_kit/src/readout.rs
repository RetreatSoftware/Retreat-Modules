//! The crawler readouts: one HUD text line per module at the top right (under the corner buttons,
//! so item windows, which sit below the top-left panels, never cover them), on a dark panel, ordered
//! by their widget ids (`hud_1_health`, `hud_2_vitals`, ...; one source of the order: the ids).

use bevy::prelude::*;
use retreat_engine_api::{HudStyle, UiHud};

/// The panel behind every crawler readout line.
pub const READOUT_PANEL: Color = Color::srgba(0.0, 0.0, 0.0, 0.55);

/// Shows `line` (text and color) in widget `id`, or hides it for `None`. Touches the HUD only when
/// something changes, so the resource is not marked changed every frame.
pub fn set_readout(hud: &mut Mut<UiHud>, id: &str, line: Option<(String, Color)>) {
    let Some((text, color)) = line else {
        if hud.widget(id).is_some_and(|state| state.visible) {
            hud.set_visible(id, false).expect("registered readout");
        }
        return;
    };
    let style = HudStyle {
        color,
        panel: Some(READOUT_PANEL),
    };
    if !hud.has_text(id, &text) {
        hud.set_text(id, text).expect("registered readout");
    }
    if !hud.has_style(id, style) {
        hud.set_style(id, style).expect("registered readout");
    }
    if !hud.widget(id).is_some_and(|state| state.visible) {
        hud.set_visible(id, true).expect("registered readout");
    }
}
