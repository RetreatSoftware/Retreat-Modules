//! `portal.enter`, `portal.leave`, `portal.interact` and the assertions.
//!
//! The three commands are player requests routed to the server. Each **starts a channel** (see
//! `channel.rs`) after the same checks the old instant trip made; the trip is `apply_enter` /
//! `apply_leave`, run when the channel completes (`complete`), or at once when the channel's
//! configured seconds are 0.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, NetLocalClient, RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    ChannelAction, CharacterSize, DungeonEntrance, DungeonEntrances, Health, MapAreas, MapMarker,
    MarkerKind, Protection, SoloPlayer, SpawnPoint, actor, character_level, city_arrival,
    local_player_id, playing_body, refused, route_request, send_character_to, ticks_from_seconds,
};

use crate::channel;
use crate::entrance::{WayOut, announce_arrival};
use crate::{EntryPortalsConfig, PortalNotice, may_enter};

/// Shows `text` to the player of `body`.
pub(crate) fn notice(world: &mut World, body: Entity, text: impl Into<String>) {
    let serial = world
        .get::<PortalNotice>(body)
        .map_or(0, |notice| notice.serial)
        + 1;
    world.entity_mut(body).insert(PortalNotice {
        text: text.into(),
        serial,
    });
}

/// Why a trip cannot start or complete.
enum Problem {
    /// The player's notice (never a command error).
    Notice(String),
    /// A broken map or setup: a command error naming what to fix.
    Failure(String),
}

/// The feet of `body` (far away without a transform).
fn feet_of(world: &World, body: Entity) -> Vec3 {
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::MAX, |transform| transform.translation);
    world.resource::<CharacterSize>().feet(center)
}

/// Whether `body` is a living character (no health: alive).
fn is_alive(world: &World, body: Entity) -> bool {
    world
        .get::<Health>(body)
        .is_none_or(|health| health.is_alive())
}

/// The entrance a trip from the city portal under `body` arrives at, or why not.
fn check_enter(world: &mut World, body: Entity) -> Result<DungeonEntrance, Problem> {
    let feet = feet_of(world, body);
    let Some(spot) = crate::portal_place::entry_place_near(world, feet) else {
        return Err(Problem::Notice("Stand in a portal to enter".to_string()));
    };
    let Some(area) = world.resource::<MapAreas>().get(&spot.dungeon.0).cloned() else {
        return Err(Problem::Failure(format!(
            "portal `{}` leads to area `{}`, which the map does not have",
            spot.name, spot.dungeon.0
        )));
    };
    let level = character_level(world, body);
    if !may_enter(level, area.rules.max_entry_level) {
        let max = area.rules.max_entry_level.unwrap_or(0);
        return Err(Problem::Notice(format!(
            "Level {level} is too high (at most {max})"
        )));
    }
    world
        .resource::<DungeonEntrances>()
        .of_area(world.resource::<MapAreas>(), &area.id)
        .cloned()
        .ok_or_else(|| {
            Problem::Failure(format!(
                "area `{}` has no entrance to arrive at; add one to the map's `dungeon_entrances`",
                area.id.0
            ))
        })
}

/// The city point a trip out through the entrance under `body` arrives at, or why not.
/// `need_way_out`: the way out must still be open (checked when starting, not when completing).
fn check_leave(world: &mut World, body: Entity, need_way_out: bool) -> Result<SpawnPoint, Problem> {
    if need_way_out && world.get::<WayOut>(body).is_none() {
        return Err(Problem::Notice("The way out is closed".to_string()));
    }
    if crate::entrance::entrance_at(world, body).is_none() {
        return Err(Problem::Notice(
            "Stand in the entrance to leave".to_string(),
        ));
    }
    city_arrival(world, Some(body)).ok_or_else(|| {
        Problem::Failure("the map has no home area spawn point to return to".to_string())
    })
}

/// The trip into the dungeon (the effect of a completed enter channel).
fn apply_enter(world: &mut World, body: Entity, entrance: &DungeonEntrance) {
    send_character_to(
        world,
        body,
        SpawnPoint {
            feet: entrance.feet,
            yaw: entrance.yaw,
        },
    );
    let config = world.resource::<EntryPortalsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let protection = ticks_from_seconds(config.protection_seconds, timestep);
    if protection > 0 {
        world.entity_mut(body).insert(Protection {
            ticks_left: protection,
        });
    }
    let way_out = ticks_from_seconds(config.way_out_seconds, timestep);
    if way_out > 0 {
        world.entity_mut(body).insert(WayOut {
            ticks_left: way_out,
        });
    }
    if world
        .get::<PortalNotice>(body)
        .is_some_and(|notice| !notice.text.is_empty())
    {
        notice(world, body, "");
    }
    announce_arrival(world, entrance);
    crate::sounds::count_trip(world, body, entrance.feet);
}

/// The trip out of the dungeon (the effect of a completed leave channel).
fn apply_leave(world: &mut World, body: Entity, place: SpawnPoint) {
    send_character_to(world, body, place);
    crate::sounds::count_trip(world, body, place.feet);
    world
        .entity_mut(body)
        .remove::<WayOut>()
        .remove::<Protection>();
    notice(world, body, "");
}

/// A channel of this module completed: checks again what can change meanwhile and makes the trip.
/// A problem shows as the player's notice (a broken setup is logged).
pub(crate) fn complete(world: &mut World, body: Entity, action: ChannelAction) {
    match action {
        ChannelAction::EnterDungeon => match check_enter(world, body) {
            Ok(entrance) => apply_enter(world, body, &entrance),
            Err(problem) => report(world, body, problem),
        },
        ChannelAction::LeaveEntrance => match check_leave(world, body, false) {
            Ok(place) => apply_leave(world, body, place),
            Err(problem) => report(world, body, problem),
        },
        ChannelAction::Extract | ChannelAction::OpenLoot | ChannelAction::OpenDoor => {}
    }
}

fn report(world: &mut World, body: Entity, problem: Problem) {
    match problem {
        Problem::Notice(text) => notice(world, body, text),
        Problem::Failure(text) => error!("entry_portals: {text}"),
    }
}

/// The body of the player who sent `args`, if it is a living character.
fn living_body(
    world: &mut World,
    args: &CommandArgs,
) -> Result<Option<Entity>, retreat_engine_api::CommandError> {
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        refused(world, args, "you are not playing a character")?;
        return Ok(None);
    };
    Ok(is_alive(world, body).then_some(body))
}

/// The press of an enter: cancels a channel in progress, else starts one (or enters at once).
fn press_enter(world: &mut World, args: &CommandArgs, body: Entity) -> CommandResult {
    if channel::current(world, body).is_some() {
        channel::cancel(world, body, "Cancelled");
        return Ok(CommandOutcome::Continue);
    }
    match check_enter(world, body) {
        Err(Problem::Notice(text)) => notice(world, body, text),
        Err(Problem::Failure(text)) => return Err(args.failure(text)),
        Ok(entrance) => {
            let ticks = channel::channel_ticks(world, ChannelAction::EnterDungeon);
            if ticks == 0 {
                apply_enter(world, body, &entrance);
            } else {
                let feet = feet_of(world, body);
                channel::begin(world, body, ChannelAction::EnterDungeon, ticks, feet);
            }
        }
    }
    Ok(CommandOutcome::Continue)
}

/// The press of a leave: cancels a channel in progress, else starts one (or leaves at once).
fn press_leave(world: &mut World, args: &CommandArgs, body: Entity) -> CommandResult {
    if channel::current(world, body).is_some() {
        channel::cancel(world, body, "Cancelled");
        return Ok(CommandOutcome::Continue);
    }
    match check_leave(world, body, true) {
        Err(Problem::Notice(text)) => notice(world, body, text),
        Err(Problem::Failure(text)) => return Err(args.failure(text)),
        Ok(place) => {
            let ticks = channel::channel_ticks(world, ChannelAction::LeaveEntrance);
            if ticks == 0 {
                apply_leave(world, body, place);
            } else {
                let feet = feet_of(world, body);
                channel::begin(world, body, ChannelAction::LeaveEntrance, ticks, feet);
            }
        }
    }
    Ok(CommandOutcome::Continue)
}

/// `portal.enter`: a player request (see the module docs).
pub(crate) fn enter_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "portal.enter".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    match living_body(world, args)? {
        Some(body) => press_enter(world, args, body),
        None => Ok(CommandOutcome::Continue),
    }
}

/// `portal.leave`: a player request: back to the city through the entrance, only for a character
/// that arrived less than the way-out time ago and stands in it.
pub(crate) fn leave_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "portal.leave".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    match living_body(world, args)? {
        Some(body) => press_leave(world, args, body),
        None => Ok(CommandOutcome::Continue),
    }
}

/// `portal.interact` (key F): the one interaction press. Cancels a channel in progress; else in a
/// dungeon entrance it leaves, anywhere else it enters (the notice says to stand in a portal).
pub(crate) fn interact_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "portal.interact".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let Some(body) = living_body(world, args)? else {
        return Ok(CommandOutcome::Continue);
    };
    let feet = feet_of(world, body);
    let in_city_portal = crate::portal_place::entry_place_near(world, feet).is_some();
    let in_entrance = world.resource::<DungeonEntrances>().near(feet).is_some();
    if in_entrance && !in_city_portal {
        press_leave(world, args, body)
    } else {
        press_enter(world, args, body)
    }
}

fn named_entity_arg(
    world: &mut World,
    args: &CommandArgs,
) -> Result<Entity, retreat_engine_api::CommandError> {
    let name: String = args.parse(0, "entity")?;
    retreat_gameplay_api::named_entity(world, &name)
        .ok_or_else(|| args.failure(format!("there is no entity `{name}`")))
}

/// `assert.protected <entity>`.
pub(crate) fn assert_protected(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let entity = named_entity_arg(world, args)?;
    if world.get::<Protection>(entity).is_some() {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure("it is not protected"))
    }
}

/// `assert.unprotected <entity>`.
pub(crate) fn assert_unprotected(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let entity = named_entity_arg(world, args)?;
    match world.get::<Protection>(entity) {
        None => Ok(CommandOutcome::Continue),
        Some(protection) => Err(args.failure(format!(
            "it is protected for {} more ticks",
            protection.ticks_left
        ))),
    }
}

/// `assert.entrance_portals <count>`: this machine sees exactly this many entrance portals.
pub(crate) fn assert_entrance_portals(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let mut markers =
        world.query_filtered::<&MapMarker, (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let found = markers
        .iter(world)
        .filter(|marker| marker.kind == MarkerKind::EntrancePortal)
        .count();
    if found == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{found} entrance portals are seen, expected {expected}"
        )))
    }
}

/// `assert.portal_notice <text...>`: this machine's player's portal notice (empty: none).
pub(crate) fn assert_notice(world: &mut World, args: &CommandArgs) -> CommandResult {
    let expected = args.rest(0).join(" ");
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )
    .ok_or_else(|| args.failure("this machine has no player"))?;
    let (body, _) = playing_body(world, player)
        .ok_or_else(|| args.failure("this machine's player is not playing"))?;
    let text = world
        .get::<PortalNotice>(body)
        .map_or(String::new(), |notice| notice.text.clone());
    if text == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the portal notice is `{text}`, expected `{expected}`"
        )))
    }
}

/// `assert.way_out <entity> <yes|no>`: whether that character may still leave through the entrance.
pub(crate) fn assert_way_out(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let entity = named_entity_arg(world, args)?;
    let wanted: String = args.parse(1, "yes or no")?;
    let open = world.get::<WayOut>(entity).is_some();
    match (wanted.as_str(), open) {
        ("yes", true) | ("no", false) => Ok(CommandOutcome::Continue),
        ("yes", false) => Err(args.failure("its way out is closed")),
        ("no", true) => Err(args.failure("its way out is still open")),
        (other, _) => Err(args.failure(format!("say yes or no, not `{other}`"))),
    }
}
