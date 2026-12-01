//! `assert.visuals_*`: what a script can check without looking at the picture.

use crate::config::CharacterVisualsConfig;
use crate::dress::VisualMotion;
use crate::layered::{AnimationLayer, Animator};
use bevy::math::ops;
use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, EntityColor, HideVisuals,
    RetiredEntity,
};
use retreat_gameplay_api::{PlayerId, PlayerRoster};

pub(crate) fn assert_state_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let player = PlayerId(args.parse(0, "player")?);
    let expected: String = args.parse(1, "state")?;
    let (motion, _) = looks_of(world, args, player)?;
    if motion.doing.name() != expected {
        return Err(args.failure(format!(
            "player {} is shown as `{}`, expected `{expected}`",
            player.0,
            motion.doing.name()
        )));
    }
    Ok(CommandOutcome::Continue)
}

pub(crate) fn assert_facing_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let player = PlayerId(args.parse(0, "player")?);
    let expected: f32 = args.parse(1, "yaw")?;
    let tolerance: f32 = args.parse(2, "tolerance")?;
    let (motion, _) = looks_of(world, args, player)?;
    // The shorter way round the circle.
    let (sin, cos) = ops::sin_cos(motion.facing - expected);
    let difference = ops::atan2(sin, cos).abs();
    if difference.is_nan() || difference > tolerance {
        return Err(args.failure(format!(
            "player {} faces {}, expected {expected} within {tolerance}",
            player.0, motion.facing
        )));
    }
    Ok(CommandOutcome::Continue)
}

pub(crate) fn assert_color_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let player = PlayerId(args.parse(0, "player")?);
    let number: usize = args.parse(1, "color number")?;
    let (_, color) = looks_of(world, args, player)?;
    let roster = &world.resource::<PlayerRoster>().0;
    if roster.get(number).map(|entry| entry.color) != Some(color) {
        return Err(args.failure(format!(
            "player {} does not have color {number} of the roster's {}",
            player.0,
            roster.len()
        )));
    }
    Ok(CommandOutcome::Continue)
}

pub(crate) fn assert_hidden_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let player = PlayerId(args.parse(0, "player")?);
    let expected: bool = args.parse(1, "hidden")?;
    let mut players =
        world.query_filtered::<(&PlayerId, Has<HideVisuals>), Without<RetiredEntity>>();
    let Some((_, hidden)) = players.iter(world).find(|(found, _)| **found == player) else {
        return Err(args.failure(format!("there is no player {}", player.0)));
    };
    if hidden != expected {
        return Err(args.failure(format!(
            "player {} hidden is {hidden}, expected {expected}",
            player.0
        )));
    }
    Ok(CommandOutcome::Continue)
}

fn looks_of(
    world: &mut World,
    args: &CommandArgs,
    player: PlayerId,
) -> Result<(VisualMotion, Color), CommandError> {
    let mut players =
        world.query_filtered::<(&PlayerId, &VisualMotion, &EntityColor), Without<RetiredEntity>>();
    players
        .iter(world)
        .find(|(found, ..)| **found == player)
        .map(|(_, motion, color)| (*motion, color.0))
        .ok_or_else(|| {
            args.failure(format!(
                "player {} has no looks yet (they are set in the frame after it appears)",
                player.0
            ))
        })
}

/// The player argument: a player number, or `me` for this machine's player.
fn player_arg(world: &World, args: &CommandArgs, index: usize) -> Result<PlayerId, CommandError> {
    let text: String = args.parse(index, "player")?;
    if text == "me" {
        return retreat_gameplay_api::local_player_id(
            *world.resource::<retreat_engine_api::NetLocalClient>(),
            *world.resource::<retreat_gameplay_api::SoloPlayer>(),
        )
        .ok_or_else(|| args.failure("this machine has no player (`me` needs one)"));
    }
    text.parse::<u32>()
        .map(PlayerId)
        .map_err(|_| args.failure(format!("<player> must be a number or `me`, got `{text}`")))
}

/// The animator of a player's layered character.
fn animator_of<'w>(
    world: &'w mut World,
    args: &CommandArgs,
    player: PlayerId,
) -> Result<Mut<'w, Animator>, CommandError> {
    if world.resource::<CharacterVisualsConfig>().layered.is_none() {
        return Err(args.failure(
            "the characters are not layered (`CharacterVisualsConfig::layered` is not set)",
        ));
    }
    let mut players =
        world.query_filtered::<(Entity, &PlayerId), (With<Animator>, Without<RetiredEntity>)>();
    let Some(entity) = players
        .iter(world)
        .find(|(_, found)| **found == player)
        .map(|(entity, _)| entity)
    else {
        return Err(args.failure(format!(
            "player {} has no animation yet (it starts in the frame after the character appears)",
            player.0
        )));
    };
    Ok(world.get_mut::<Animator>(entity).expect("queried"))
}

/// `visuals.freeze <player|me> <on|off>`: stops (or restarts) a layered character's animation
/// clock, so its pose holds for a picture.
pub(crate) fn freeze_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let player = player_arg(world, args, 0)?;
    let frozen = match args.parse::<String>(1, "on|off")?.as_str() {
        "on" => true,
        "off" => false,
        other => return Err(args.failure(format!("give on or off, got `{other}`"))),
    };
    animator_of(world, args, player)?.frozen = frozen;
    Ok(CommandOutcome::Continue)
}

/// `visuals.pose <player|me> <clip|off> [seconds]`: shows one clip alone on the whole body at a
/// fixed time (a close-up of any clip, also one the rules would not pick now), or goes back to
/// the rules.
pub(crate) fn pose_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let player = player_arg(world, args, 0)?;
    let clip: String = args.parse(1, "clip")?;
    if clip == "off" {
        args.expect_count(2)?;
        animator_of(world, args, player)?.posed = None;
        return Ok(CommandOutcome::Continue);
    }
    args.expect_count(3)?;
    let seconds: f32 = args.parse(2, "seconds")?;
    let known = {
        let config = world.resource::<CharacterVisualsConfig>();
        config
            .layered
            .as_ref()
            .map(|layered| layered.animations.clip(&clip).is_some())
    };
    if known == Some(false) {
        return Err(args.failure(format!("there is no clip `{clip}`")));
    }
    if !(seconds.is_finite() && seconds >= 0.0) {
        return Err(args.failure(format!("seconds must be 0 or more, got {seconds}")));
    }
    animator_of(world, args, player)?.posed = Some((clip, seconds));
    Ok(CommandOutcome::Continue)
}

/// `assert.visuals_clip <player|me> <base|arms|upper> <clip|nothing>`: the clip shows on that
/// layer now (with weight above 0), or the layer shows nothing.
pub(crate) fn assert_clip_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let player = player_arg(world, args, 0)?;
    let layer_name: String = args.parse(1, "layer")?;
    let expected: String = args.parse(2, "clip")?;
    let Some(layer) = AnimationLayer::ALL
        .into_iter()
        .find(|layer| layer.name() == layer_name)
    else {
        return Err(args.failure(format!(
            "<layer> must be base, arms or upper, got `{layer_name}`"
        )));
    };
    let animator = animator_of(world, args, player)?;
    let playing: Vec<String> = animator
        .playing(layer)
        .iter()
        .map(|entry| format!("{} ({:.2})", entry.clip, entry.weight))
        .collect();
    let found = if expected == "nothing" {
        playing.is_empty()
    } else {
        animator
            .playing(layer)
            .iter()
            .any(|entry| entry.clip == expected)
    };
    if found {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "player {} shows {} on its {layer_name} layer, expected {expected}",
            player.0,
            if playing.is_empty() {
                "nothing".to_string()
            } else {
                playing.join(", ")
            }
        )))
    }
}
