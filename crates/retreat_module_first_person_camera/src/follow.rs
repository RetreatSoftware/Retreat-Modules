//! Placing every eye camera and marking whose eyes they look through.

use crate::MODULE_ID;
use crate::config::FirstPersonConfig;
use bevy::prelude::*;
use retreat_engine_api::{CameraProjection, DrawnPose, GameCamera, NetLocalClient, RetiredEntity};
use retreat_gameplay_api::{
    CameraDriver, CharacterSize, LookAngles, PlayerId, SeenFromEyes, SoloPlayer, horizontal_axes,
    local_player_id, view_direction,
};

/// On a camera that looks through a player's eyes.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct EyeCamera {
    /// `None` follows this machine's player.
    pub player: Option<PlayerId>,
}

/// Where the eyes of a character whose feet are at `feet` are: `eye_height` up and `forward`
/// ahead along the look's yaw (pitch does not move the eyes).
pub fn eye_position(
    feet: Vec3,
    look: LookAngles,
    eye_height: f32,
    config: &FirstPersonConfig,
) -> Vec3 {
    let (forward, _) = horizontal_axes(look.yaw);
    feet + Vec3::Y * eye_height + forward * config.forward
}

type Undrawn = (With<PlayerId>, Without<DrawnPose>);

/// Asks the engine where each player is drawn: the camera follows the picture, not the tick.
pub(crate) fn track_drawn_poses(
    players: Query<(Entity, &Transform), Undrawn>,
    mut commands: Commands,
) {
    for (entity, transform) in &players {
        commands.entity(entity).insert(DrawnPose {
            translation: transform.translation,
            rotation: transform.rotation,
        });
    }
}

pub(crate) fn place_cameras(world: &mut World) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let config = world.resource::<FirstPersonConfig>().clone();
    let size = *world.resource::<CharacterSize>();
    let cameras: Vec<(Entity, EyeCamera)> = world
        .query::<(Entity, &EyeCamera, Option<&CameraDriver>)>()
        .iter(world)
        .filter(|(_, _, driver)| *driver == Some(&CameraDriver(MODULE_ID)))
        .map(|(entity, camera, _)| (entity, *camera))
        .collect();
    let players: Vec<(Entity, PlayerId, Vec3, LookAngles, bool)> = world
        .query_filtered::<(
            Entity,
            &PlayerId,
            &DrawnPose,
            Option<&LookAngles>,
            Has<SeenFromEyes>,
        ), Without<RetiredEntity>>()
        .iter(world)
        .map(|(entity, player, drawn, look, seen)| {
            (
                entity,
                *player,
                drawn.translation,
                look.copied().unwrap_or_default(),
                seen,
            )
        })
        .collect();
    let mut seen_now: Vec<Entity> = Vec::new();
    for (camera, follow) in cameras {
        let Some(wanted) = follow.player.or(local) else {
            continue;
        };
        let Some(&(entity, _, center, look, _)) =
            players.iter().find(|(_, player, ..)| *player == wanted)
        else {
            continue;
        };
        seen_now.push(entity);
        let position = eye_position(size.feet(center), look, size.eye_height, &config);
        if let Some(mut game_camera) = world.get_mut::<GameCamera>(camera) {
            game_camera.set_if_neq(GameCamera {
                position,
                target: position + view_direction(look),
                up: Vec3::Y,
                projection: CameraProjection::Perspective {
                    fov_degrees: config.fov_degrees,
                },
            });
        }
    }
    for (entity, _, _, _, seen) in players {
        let wanted = seen_now.contains(&entity);
        if wanted && !seen {
            world.entity_mut(entity).insert(SeenFromEyes);
        } else if !wanted && seen {
            world.entity_mut(entity).remove::<SeenFromEyes>();
        }
    }
}
