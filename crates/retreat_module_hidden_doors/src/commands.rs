//! `door.open_now`, `door.close_now` and the assertions.

use bevy::prelude::*;
use retreat_engine_api::{CommandArgs, CommandOutcome, CommandResult};
use retreat_gameplay_api::route_request;

use crate::HiddenDoorsConfig;
use crate::door::{
    HiddenDoorState, close_door, door_entity_name, doors_here, open_door, piece_entity_name,
    roll_fraction,
};

/// The configured door named by argument 0, or an error listing the known doors.
fn configured_door(
    world: &World,
    args: &CommandArgs,
) -> Result<String, retreat_engine_api::CommandError> {
    let door: String = args.parse(0, "door")?;
    let config = world.resource::<HiddenDoorsConfig>();
    if config.door(&door).is_some() {
        return Ok(door);
    }
    let known: Vec<&str> = config
        .doors
        .iter()
        .map(|door| door.piece.as_str())
        .collect();
    Err(args.failure(format!(
        "no hidden door `{door}`; doors (map piece names in HiddenDoorsConfig::doors): {}",
        if known.is_empty() {
            "none".to_string()
        } else {
            known.join(", ")
        }
    )))
}

/// This machine's door entity of `door` and its state, or an error saying why there is none.
fn door_here(
    world: &mut World,
    args: &CommandArgs,
    door: &str,
) -> Result<(Entity, HiddenDoorState), retreat_engine_api::CommandError> {
    doors_here(world).remove(door).ok_or_else(|| {
        args.failure(format!(
            "there is no `{}` here: it appears once its map piece `{}` exists (is the map loaded? on a client: is the character in that area?)",
            door_entity_name(door),
            piece_entity_name(door)
        ))
    })
}

/// `door.open_now <door>`: opens it now (routed to the server; already open: nothing).
pub(crate) fn open_now_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let door = configured_door(world, args)?;
    if !route_request(world, format!("door.open_now {door}")) {
        return Ok(CommandOutcome::Continue);
    }
    let (entity, _) = door_here(world, args, &door)?;
    open_door(world, entity);
    Ok(CommandOutcome::Continue)
}

/// `door.close_now <door>`: closes it now (routed to the server; already closed: nothing).
pub(crate) fn close_now_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let door = configured_door(world, args)?;
    if !route_request(world, format!("door.close_now {door}")) {
        return Ok(CommandOutcome::Continue);
    }
    let (entity, _) = door_here(world, args, &door)?;
    close_door(world, entity);
    Ok(CommandOutcome::Continue)
}

/// `assert.door <door> <open|closed>`: this machine's shared state of the door.
pub(crate) fn assert_door_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let door = configured_door(world, args)?;
    let wanted: String = args.parse(1, "open|closed")?;
    let want_open = match wanted.as_str() {
        "open" => true,
        "closed" => false,
        other => {
            return Err(args.failure(format!("expected `open` or `closed`, got `{other}`")));
        }
    };
    let (_, state) = door_here(world, args, &door)?;
    if state.open != want_open {
        return Err(args.failure(format!(
            "door `{door}` is {}, expected {wanted}",
            if state.open { "open" } else { "closed" }
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.door_rolled <door> <fraction>`: the roll has gone at least that far (0 to 1).
pub(crate) fn assert_rolled_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let door = configured_door(world, args)?;
    let at_least: f32 = args.parse(1, "fraction")?;
    if !(0.0..=1.0).contains(&at_least) {
        return Err(args.failure(format!("fraction goes from 0 to 1, got {at_least}")));
    }
    let (_, state) = door_here(world, args, &door)?;
    let fraction = roll_fraction(world, &state);
    if fraction + 1e-4 < at_least {
        return Err(args.failure(format!(
            "door `{door}` has rolled {fraction:.3} (open: {}), expected at least {at_least}",
            state.open
        )));
    }
    Ok(CommandOutcome::Continue)
}
