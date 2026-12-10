//! How a door looks (render only, every frame from shared state): while open the piece's own
//! drawing is hidden and the look entity `hidden_door_<piece>/look` rolls aside; while closed the
//! look is hidden and the piece draws as the map made it.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{BoxVisual, CharacterVisual, HideVisuals};

use crate::HiddenDoorsConfig;
use crate::door::{door_look_name, doors_here, piece_box, piece_entity, roll_fraction, roll_pose};

/// The dirt brown of the default look.
const DIRT_BROWN: Color = Color::srgb(0.42, 0.3, 0.18);

/// What this machine drew per door.
#[derive(Default)]
pub(crate) struct DrawnDoors {
    /// Look entity per piece.
    looks: BTreeMap<String, Entity>,
    /// Pieces this module hid (only those are shown again).
    hidden: BTreeMap<String, Entity>,
}

fn spawn_look(world: &mut World, piece: &str, half_extents: Vec3) -> Entity {
    let model = world.resource::<HiddenDoorsConfig>().model.clone();
    let mut look = world.spawn((
        Name::new(door_look_name(piece)),
        Transform::default(),
        Visibility::default(),
        HideVisuals,
    ));
    match model {
        Some(path) => look.insert(CharacterVisual {
            model: Some(path),
            ..default()
        }),
        None => look.insert(BoxVisual {
            size: half_extents * 2.0,
            color: DIRT_BROWN,
            glow: 0.0,
        }),
    };
    look.id()
}

/// Every frame: the piece and the look follow each door's shared state.
pub(crate) fn dress_doors(world: &mut World, mut drawn: Local<DrawnDoors>) {
    let config = world.resource::<HiddenDoorsConfig>().clone();
    if config.doors.is_empty() {
        return;
    }
    let states = doors_here(world);
    for door in &config.doors {
        let Some(piece) = piece_entity(world, &door.piece) else {
            continue;
        };
        let Some((transform, half)) = piece_box(world, piece) else {
            continue;
        };
        let look = match drawn.looks.get(&door.piece) {
            Some(look) if world.get_entity(*look).is_ok() => *look,
            _ => {
                let look = spawn_look(world, &door.piece, half);
                drawn.looks.insert(door.piece.clone(), look);
                look
            }
        };
        let state = states.get(&door.piece).map(|(_, state)| state.clone());
        let open = state.as_ref().is_some_and(|state| state.open);
        if open {
            let fraction = state.map_or(0.0, |state| roll_fraction(world, &state));
            let pose = roll_pose(fraction, door.roll_direction, door.roll_distance, half.y);
            let placed = Transform {
                translation: transform.translation + pose.offset,
                rotation: pose.rotation() * transform.rotation,
                scale: Vec3::ONE,
            };
            let mut look_entity = world.entity_mut(look);
            if look_entity.get::<Transform>() != Some(&placed) {
                look_entity.insert(placed);
            }
            if look_entity.contains::<HideVisuals>() {
                look_entity.remove::<HideVisuals>();
            }
            if !world.entity(piece).contains::<HideVisuals>() {
                world.entity_mut(piece).insert(HideVisuals);
                drawn.hidden.insert(door.piece.clone(), piece);
            }
        } else {
            if !world.entity(look).contains::<HideVisuals>() {
                world.entity_mut(look).insert(HideVisuals);
            }
            if drawn.hidden.remove(&door.piece) == Some(piece) {
                world.entity_mut(piece).remove::<HideVisuals>();
            }
        }
    }
}
