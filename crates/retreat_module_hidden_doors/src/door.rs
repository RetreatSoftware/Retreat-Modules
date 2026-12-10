//! The door's shared state, its names, the pure reach and roll rules, and the systems that keep the
//! door entities and the pieces' `Intangible` in step with it.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    Intangible, NetPose, NetState, NetZoneWide, PhysicsBody, PhysicsShape, RemoveNetEntity,
    RetiredEntity,
};
use retreat_gameplay_api::{DungeonReset, MapAreas, is_authority, ticks_from_seconds};
use serde::{Deserialize, Serialize};

use crate::{HiddenDoor, HiddenDoorsConfig};

/// One door's shared state (on the bodyless entity `hidden_door_<piece>`).
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct HiddenDoorState {
    /// The map piece's name (the door's id).
    pub piece: String,
    /// Open: the piece is pass-through and drawn rolled aside.
    pub open: bool,
    /// Ticks of the roll done since it opened (counts up to the roll's ticks, then stays).
    pub roll_ticks: u32,
    /// How many times it opened (sound ids).
    pub opened: u32,
}

impl NetState for HiddenDoorState {
    const ID: &'static str = "hidden_doors.door";
}

/// The entity name of a map piece made by the arena module (`arena/<piece>`; mirrors
/// `retreat_module_arena::piece_entity_name`, since modules never depend on each other).
pub fn piece_entity_name(piece: &str) -> String {
    format!("arena/{piece}")
}

/// The shared door entity's name: `hidden_door_<piece>`.
pub fn door_entity_name(piece: &str) -> String {
    format!("hidden_door_{piece}")
}

/// The local look entity's name (the rolling wall drawn while open): `hidden_door_<piece>/look`.
pub fn door_look_name(piece: &str) -> String {
    format!("{}/look", door_entity_name(piece))
}

/// How far `feet` are from the piece's footprint (horizontal metres, 0 on or above it), or `None`
/// when the feet are not between `reach` below the piece's bottom and its top. `piece` is the
/// piece's transform (its middle), `half_extents` half its box. Pure.
pub fn distance_to_piece(
    piece: &Transform,
    half_extents: Vec3,
    feet: Vec3,
    reach: f32,
) -> Option<f32> {
    let local = piece.rotation.inverse() * (feet - piece.translation);
    if local.y < -half_extents.y - reach || local.y > half_extents.y {
        return None;
    }
    let outside = Vec2::new(
        (local.x.abs() - half_extents.x).max(0.0),
        (local.z.abs() - half_extents.z).max(0.0),
    );
    Some(outside.length())
}

/// Where the rolling look is relative to the piece: an offset and a rotation.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RollPose {
    /// From the piece's middle, world metres.
    pub offset: Vec3,
    /// The horizontal axis it turns about (`up x direction`), unit length.
    pub axis: Vec3,
    /// Radians turned about `axis` (positive rolls forward along the direction).
    pub angle: f32,
}

impl RollPose {
    /// The rotation as a quaternion.
    pub fn rotation(&self) -> Quat {
        Quat::from_axis_angle(self.axis, self.angle)
    }
}

/// The roll at `fraction` (0 closed to 1 done; clamped) of a wall rolling `distance` metres along
/// the horizontal unit `direction`, as a wheel of `radius`: eased with smoothstep, the turn is the
/// distance covered over the radius (0 for a radius of 0). Pure.
pub fn roll_pose(fraction: f32, direction: Vec3, distance: f32, radius: f32) -> RollPose {
    let t = fraction.clamp(0.0, 1.0);
    let eased = t * t * (3.0 - 2.0 * t);
    let covered = distance * eased;
    let axis = Vec3::Y.cross(direction).try_normalize().unwrap_or(Vec3::X);
    RollPose {
        offset: direction * covered,
        axis,
        angle: if radius > 0.0 { covered / radius } else { 0.0 },
    }
}

/// Ticks the roll of `door` takes (at least 1).
pub(crate) fn roll_ticks_total(world: &World, door: &HiddenDoor) -> u32 {
    ticks_from_seconds(
        door.roll_seconds,
        world.resource::<Time<Fixed>>().timestep(),
    )
    .max(1)
}

/// How far the roll of `state` has gone (0 to 1), by its door's config.
pub(crate) fn roll_fraction(world: &World, state: &HiddenDoorState) -> f32 {
    if !state.open {
        return 0.0;
    }
    let Some(door) = world.resource::<HiddenDoorsConfig>().door(&state.piece) else {
        return 0.0;
    };
    let total = roll_ticks_total(world, door);
    (state.roll_ticks as f32 / total as f32).clamp(0.0, 1.0)
}

/// The piece entity of each door seen on this machine (a local cache of entity ids; checked on
/// every use).
#[derive(Resource, Debug, Default)]
pub(crate) struct DoorPieces {
    found: BTreeMap<String, Entity>,
    /// Named entities appeared since the doors were last looked for.
    pub new_names: bool,
}

/// The piece entity of door `piece`, if it exists on this machine.
pub(crate) fn piece_entity(world: &mut World, piece: &str) -> Option<Entity> {
    let name = piece_entity_name(piece);
    let cached = world.resource::<DoorPieces>().found.get(piece).copied();
    if let Some(entity) = cached
        && world
            .get::<Name>(entity)
            .is_some_and(|found| found.as_str() == name)
    {
        return Some(entity);
    }
    let mut query =
        world.query_filtered::<(Entity, &Name), (With<PhysicsBody>, Without<RetiredEntity>)>();
    let entity = query
        .iter(world)
        .find(|(_, found)| found.as_str() == name)
        .map(|(entity, _)| entity)?;
    world
        .resource_mut::<DoorPieces>()
        .found
        .insert(piece.to_string(), entity);
    Some(entity)
}

/// The piece's transform and half extents, if it is a cuboid body.
pub(crate) fn piece_box(world: &World, entity: Entity) -> Option<(Transform, Vec3)> {
    let transform = *world.get::<Transform>(entity)?;
    match world.get::<PhysicsBody>(entity)?.shape {
        PhysicsShape::Cuboid { half_extents } => Some((transform, half_extents)),
        _ => None,
    }
}

/// Every live door entity on this machine: entity and state, by piece name.
pub(crate) fn doors_here(world: &mut World) -> BTreeMap<String, (Entity, HiddenDoorState)> {
    let mut query = world.query_filtered::<(Entity, &HiddenDoorState), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    query
        .iter(world)
        .map(|(entity, state)| (state.piece.clone(), (entity, state.clone())))
        .collect()
}

/// Notes that named entities appeared (a map loaded), so missing doors are looked for again.
pub(crate) fn note_new_names(added: Query<(), Added<Name>>, mut pieces: ResMut<DoorPieces>) {
    if !added.is_empty() {
        pieces.new_names = true;
    }
}

/// Where the game is decided: spawns the door entity of every configured door whose piece exists.
pub(crate) fn spawn_doors(world: &mut World) {
    if !std::mem::take(&mut world.resource_mut::<DoorPieces>().new_names) || !is_authority(world) {
        return;
    }
    let config = world.resource::<HiddenDoorsConfig>().clone();
    let existing = doors_here(world);
    for door in &config.doors {
        if existing.contains_key(&door.piece) {
            continue;
        }
        let Some(piece) = piece_entity(world, &door.piece) else {
            continue;
        };
        let Some((transform, _)) = piece_box(world, piece) else {
            error!(
                "hidden_doors: the piece `{}` of door `{}` is not a cuboid body; the door is skipped (use a box piece)",
                piece_entity_name(&door.piece),
                door.piece
            );
            continue;
        };
        world.spawn((
            Name::new(door_entity_name(&door.piece)),
            HiddenDoorState {
                piece: door.piece.clone(),
                open: false,
                roll_ticks: 0,
                opened: 0,
            },
            NetPose::at(transform.translation),
            Transform::from_translation(transform.translation),
            NetZoneWide,
        ));
    }
}

/// Opens the door entity `door` (where the game is decided).
pub(crate) fn open_door(world: &mut World, door: Entity) {
    if let Some(mut state) = world.get::<HiddenDoorState>(door).cloned()
        && !state.open
    {
        state.open = true;
        state.roll_ticks = 0;
        state.opened += 1;
        world.entity_mut(door).insert(state);
    }
}

/// Closes the door entity `door` (where the game is decided).
pub(crate) fn close_door(world: &mut World, door: Entity) {
    if let Some(mut state) = world.get::<HiddenDoorState>(door).cloned()
        && state.open
    {
        state.open = false;
        state.roll_ticks = 0;
        world.entity_mut(door).insert(state);
    }
}

/// A reset dungeon (`DungeonReset`) closes its doors again (where the game is decided).
pub(crate) fn close_reset_doors(
    world: &mut World,
    reader: &mut bevy::ecs::system::SystemState<MessageReader<DungeonReset>>,
) {
    let resets: Vec<DungeonReset> = reader
        .get_mut(world)
        .expect("the reset messages are registered")
        .read()
        .cloned()
        .collect();
    if resets.is_empty() || !is_authority(world) {
        return;
    }
    let areas = world.resource::<MapAreas>().clone();
    for (_, (entity, state)) in doors_here(world) {
        if !state.open {
            continue;
        }
        let at = world
            .get::<NetPose>(entity)
            .map_or(Vec3::MAX, |pose| pose.translation);
        let reset = areas
            .at(at)
            .is_some_and(|area| resets.iter().any(|reset| reset.area == area.id));
        if reset {
            close_door(world, entity);
        }
    }
}

/// Every machine: an open door's roll counts up to its end.
pub(crate) fn advance_rolls(world: &mut World) {
    for (_, (entity, mut state)) in doors_here(world) {
        if !state.open {
            continue;
        }
        let Some(door) = world
            .resource::<HiddenDoorsConfig>()
            .door(&state.piece)
            .cloned()
        else {
            continue;
        };
        if state.roll_ticks < roll_ticks_total(world, &door) {
            state.roll_ticks += 1;
            world.entity_mut(entity).insert(state);
        }
    }
}

/// Every machine: the piece of an open door is `Intangible`, of a closed one solid. Pieces of
/// doors this machine has no entity for are left as they are (the server's value arrives with the
/// piece's own state).
pub(crate) fn sync_piece_tangibility(world: &mut World) {
    for (piece, (_, state)) in doors_here(world) {
        let Some(entity) = piece_entity(world, &piece) else {
            continue;
        };
        let intangible = world.get::<Intangible>(entity).is_some();
        if state.open && !intangible {
            world.entity_mut(entity).insert(Intangible);
        } else if !state.open && intangible {
            world.entity_mut(entity).remove::<Intangible>();
        }
    }
}
