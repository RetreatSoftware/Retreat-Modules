//! `first_person.*`.

use crate::MODULE_ID;
use crate::config::FirstPersonConfig;
use crate::follow::{EyeCamera, eye_position};
use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, DrawnPose, GameCamera,
};
use retreat_gameplay_api::{CameraDriver, CharacterSize, LookAngles, PlayerId, local_player_id};

pub(crate) fn follow_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let has_player = !args.rest(1).is_empty();
    args.expect_count(if has_player { 2 } else { 1 })?;
    let camera = find_camera(world, args)?;
    let player = if has_player {
        Some(PlayerId(args.parse(1, "player")?))
    } else {
        None
    };
    world
        .entity_mut(camera)
        .insert((EyeCamera { player }, CameraDriver(MODULE_ID)));
    Ok(CommandOutcome::Continue)
}

pub(crate) fn stop_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let camera = find_camera(world, args)?;
    world.entity_mut(camera).remove::<EyeCamera>();
    if world.get::<CameraDriver>(camera) == Some(&CameraDriver(MODULE_ID)) {
        world.entity_mut(camera).remove::<CameraDriver>();
    }
    Ok(CommandOutcome::Continue)
}

/// The camera is at the followed player's eyes (within 5 cm of where they are drawn) and looks
/// along its look.
pub(crate) fn assert_eyes_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let camera = find_camera(world, args)?;
    let Some(follow) = world.get::<EyeCamera>(camera).copied() else {
        return Err(args.failure(
            "the camera is not a first-person camera: run `first_person.follow <camera>` first",
        ));
    };
    if world.get::<CameraDriver>(camera) != Some(&CameraDriver(MODULE_ID)) {
        return Err(args.failure(
            "another camera module drives this camera (a later `*.follow` took it over)",
        ));
    }
    let Some(placed) = world
        .get::<GameCamera>(camera)
        .map(|placed| placed.position)
    else {
        return Err(args.failure("the camera has no GameCamera"));
    };
    let wanted = follow
        .player
        .or_else(|| local_player_id(*world.resource(), *world.resource()));
    let mut players = world.query::<(&PlayerId, &DrawnPose, Option<&LookAngles>)>();
    let Some((center, look)) = players
        .iter(world)
        .find(|(player, ..)| Some(**player) == wanted)
        .map(|(_, drawn, look)| (drawn.translation, look.copied().unwrap_or_default()))
    else {
        return Err(args.failure("the camera follows no drawn player"));
    };
    let size = *world.resource::<CharacterSize>();
    let config = world.resource::<FirstPersonConfig>().clone();
    let eyes = eye_position(size.feet(center), look, size.eye_height, &config);
    let off = placed.distance(eyes);
    if off > 0.05 {
        return Err(args.failure(format!(
            "the camera is {off} m from the eyes at {eyes}, expected at most 0.05"
        )));
    }
    Ok(CommandOutcome::Continue)
}

fn find_camera(world: &mut World, args: &CommandArgs) -> Result<Entity, CommandError> {
    let name: String = args.parse(0, "camera")?;
    let mut cameras = world.query_filtered::<(Entity, &Name), With<GameCamera>>();
    cameras
        .iter(world)
        .find(|(_, found)| found.as_str() == name)
        .map(|(entity, _)| entity)
        .ok_or_else(|| args.failure(format!("there is no camera named `{name}`")))
}
