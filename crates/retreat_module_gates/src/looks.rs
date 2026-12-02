//! How gates look and the rank text. Render only.

use bevy::prelude::*;
use retreat_engine_api::{
    BoxVisual, HudStyle, NetLocalClient, NetPose, RemoveNetEntity, RetiredEntity, UiHud,
    VisualMotion,
};
use retreat_gameplay_api::{CharacterSize, EntryGate, SoloPlayer, local_player_id, playing_body};

use crate::{GatesConfig, RANK_WIDGET, rank_text};

const TEXT_PANEL: Color = Color::srgba(0.05, 0.05, 0.08, 0.7);

/// A gate: a tall glowing portal in its rank's color, turning slowly.
pub(crate) fn dress_gates(
    gates: Query<(Entity, &EntryGate), Added<EntryGate>>,
    config: Res<GatesConfig>,
    mut commands: Commands,
) {
    for (entity, gate) in &gates {
        commands.entity(entity).insert((
            BoxVisual {
                // Centered on the floor at the gate's feet: twice as tall as what shows.
                size: Vec3::new(1.8, 6.0, 0.3),
                color: config.color(gate.shown_rank),
                glow: 1.6,
            },
            VisualMotion {
                turn: 0.6,
                bob_height: 0.0,
                bob_seconds: 1.0,
            },
        ));
    }
}

/// The text of the gate nearest to `feet` within `metres`, if any. Pure.
pub fn nearest_gate_text(feet: Vec3, metres: f32, gates: &[(Vec3, EntryGate)]) -> Option<String> {
    gates
        .iter()
        .map(|(at, gate)| (at.xz().distance(feet.xz()), gate))
        .filter(|(distance, _)| *distance <= metres)
        .min_by(|a, b| a.0.total_cmp(&b.0))
        .map(|(_, gate)| rank_text(gate.shown_rank, gate.cleared))
}

/// The rank of the nearest gate shows at the top center while this machine's character is near it.
pub(crate) fn show_rank_text(world: &mut World) {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let size = *world.resource::<CharacterSize>();
    let metres = world.resource::<GatesConfig>().rank_text_metres;
    let feet = player
        .and_then(|player| playing_body(world, player))
        .and_then(|(body, _)| {
            world
                .get::<Transform>(body)
                .map(|t| size.feet(t.translation))
        });
    let text = feet.and_then(|feet| {
        let mut query = world.query_filtered::<(&NetPose, &EntryGate), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>();
        let gates: Vec<(Vec3, EntryGate)> = query
            .iter(world)
            .map(|(pose, gate)| (pose.translation, gate.clone()))
            .collect();
        nearest_gate_text(feet, metres, &gates)
    });
    let color = text
        .as_ref()
        .and_then(|_| nearest_color(world, feet?, metres))
        .unwrap_or(Color::WHITE);
    let mut hud = world.resource_mut::<UiHud>();
    let wanted = text.unwrap_or_default();
    let visible = !wanted.is_empty();
    if !hud.has_text(RANK_WIDGET, &wanted) {
        hud.set_text(RANK_WIDGET, wanted).expect("registered");
    }
    let style = HudStyle {
        color,
        panel: Some(TEXT_PANEL),
    };
    if !hud.has_style(RANK_WIDGET, style) {
        hud.set_style(RANK_WIDGET, style).expect("registered");
    }
    if hud.widget(RANK_WIDGET).is_some_and(|state| state.visible) != visible {
        hud.set_visible(RANK_WIDGET, visible).expect("registered");
    }
}

/// The rank color of the gate nearest to `feet` within `metres`.
fn nearest_color(world: &mut World, feet: Vec3, metres: f32) -> Option<Color> {
    let config = world.resource::<GatesConfig>().clone();
    let mut query = world
        .query_filtered::<(&NetPose, &EntryGate), (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    query
        .iter(world)
        .map(|(pose, gate)| (pose.translation.xz().distance(feet.xz()), gate.shown_rank))
        .filter(|(distance, _)| *distance <= metres)
        .min_by(|a, b| a.0.total_cmp(&b.0))
        .map(|(_, rank)| config.color(rank))
}

#[cfg(test)]
mod tests {
    use super::nearest_gate_text;
    use bevy::prelude::*;
    use retreat_gameplay_api::{AreaId, EntryGate, GateRank};

    fn gate(rank: GateRank, cleared: bool) -> EntryGate {
        EntryGate {
            dungeon: AreaId("d".to_string()),
            shown_rank: rank,
            reach: 2.0,
            cleared,
        }
    }

    #[test]
    fn the_nearest_gate_within_reach_names_its_rank() {
        let gates = vec![
            (Vec3::new(5.0, 0.0, 0.0), gate(GateRank::C, false)),
            (Vec3::new(2.0, 0.0, 0.0), gate(GateRank::A, true)),
        ];
        assert_eq!(
            nearest_gate_text(Vec3::ZERO, 8.0, &gates).as_deref(),
            Some("Rank A gate (cleared)")
        );
        assert_eq!(
            nearest_gate_text(Vec3::new(-10.0, 0.0, 0.0), 8.0, &gates),
            None
        );
    }
}
