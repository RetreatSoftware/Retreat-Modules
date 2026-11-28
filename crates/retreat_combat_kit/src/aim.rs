//! Aiming (free aim, decided with the user): the camera looks over a shoulder and an attack leaves
//! the body, so the body is aimed at what the center of the screen shows.

use bevy::math::ops;
use bevy::prelude::*;
use retreat_engine_api::{GameCamera, NetViewTick, RayCast, RemoteInterpolation, cast_ray_at};
use retreat_gameplay_api::LookAngles;

use crate::who::dead_combatants;

/// The view angles from `eye` towards `target`; `None` when they are the same point.
pub fn aim_angles(eye: Vec3, target: Vec3) -> Option<LookAngles> {
    let direction = (target - eye).try_normalize()?;
    Some(LookAngles {
        yaw: ops::atan2(-direction.x, -direction.z),
        pitch: ops::asin(direction.y.clamp(-1.0, 1.0)),
    })
}

/// The server tick others are drawn at, or 0 ("now") when this machine draws nobody from the
/// server's past.
pub fn view_tick_for(world: &mut World, own: Entity) -> f64 {
    let mut others = world.query_filtered::<Entity, With<RemoteInterpolation>>();
    if others.iter(world).any(|other| other != own) {
        world.resource::<NetViewTick>().for_input()
    } else {
        0.0
    }
}

/// The angles from `from` (where the attack leaves the body) to what the center of the first
/// camera (by name) shows within `range`; without a camera, the body's own view.
pub fn aim_from_view(
    world: &mut World,
    own: Entity,
    from: Vec3,
    range: f32,
    view_tick: f64,
) -> Option<LookAngles> {
    let mut cameras = world.query::<(&Name, &GameCamera)>();
    let camera = cameras
        .iter(world)
        .min_by(|a, b| a.0.as_str().cmp(b.0.as_str()))
        .map(|(_, camera)| camera.clone());
    let Some(camera) = camera else {
        return world.get::<LookAngles>(own).copied();
    };
    let forward = (camera.target - camera.position).try_normalize()?;
    // Starts level with the body: what is between the camera and the body is not a target.
    let start = camera.position + forward * (from - camera.position).dot(forward).max(0.0);
    let mut exclude = dead_combatants(world);
    exclude.push(own);
    let reach = range + camera.position.distance(from);
    let cast = RayCast {
        origin: start,
        direction: forward,
        max_distance: reach,
        exclude,
    };
    let target =
        cast_ray_at(world, &cast, view_tick).map_or(start + forward * reach, |hit| hit.point);
    aim_angles(from, target)
}
