//! Opening by channel (the contract's `Channel`, like `world_loot` and `extraction_portals`):
//! `door.use` (F) next to a closed door starts it; the door opens only when it completes.
//!
//! - Pressing again cancels. Dying, a hit that takes points, an attack, moving
//!   (`channel_interruption`), leaving reach or the door being opened meanwhile cancels it with a
//!   `ChannelNotice` and no effect.
//! - F is shared with other modules: with no closed door in reach, or while the body channels
//!   another module's action, nothing happens (no error, no notice).
//! - Only where the game is decided does a channel complete or cancel; every machine counts the
//!   bar down.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    AttackStarted, Channel, ChannelAction, ChannelNotice, CharacterSize, Health, HitApplied,
    PlayerId, actor, channel_interruption, character_of, is_authority, next_channel_notice,
    refused, route_request, ticks_from_seconds,
};

use crate::HiddenDoorsConfig;
use crate::door::{distance_to_piece, doors_here, open_door, piece_box, piece_entity};

/// The hits and attacks of this tick, read once for every channel.
#[derive(Resource, Debug, Default)]
pub(crate) struct ChannelEvents {
    /// Bodies that lost hit points this tick.
    pub hurt: Vec<Entity>,
    /// Bodies that started an attack or an ability this tick.
    pub attackers: Vec<Entity>,
}

/// Reads this tick's messages (every machine, every tick: messages are not rewound).
pub(crate) fn read_events(
    mut hits: MessageReader<HitApplied>,
    mut attacks: MessageReader<AttackStarted>,
    mut events: ResMut<ChannelEvents>,
) {
    events.hurt = hits
        .read()
        .filter(|hit| hit.amount > 0)
        .map(|hit| hit.target)
        .collect();
    events.attackers = attacks.read().map(|attack| attack.attacker).collect();
}

fn feet_of(world: &World, body: Entity) -> Vec3 {
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::MAX, |transform| transform.translation);
    world.resource::<CharacterSize>().feet(center)
}

/// The nearest door in reach of `feet` that is open (`open` true) or closed (false): its entity
/// and piece name (ties by piece name).
pub(crate) fn door_in_reach(world: &mut World, feet: Vec3, open: bool) -> Option<(Entity, String)> {
    let config = world.resource::<HiddenDoorsConfig>().clone();
    let mut best: Option<(f32, Entity, String)> = None;
    for (piece, (entity, state)) in doors_here(world) {
        if state.open != open {
            continue;
        }
        let Some(door) = config.door(&piece) else {
            continue;
        };
        let Some((transform, half)) =
            piece_entity(world, &piece).and_then(|found| piece_box(world, found))
        else {
            continue;
        };
        let Some(distance) = distance_to_piece(&transform, half, feet, door.reach) else {
            continue;
        };
        if distance <= door.reach && best.as_ref().is_none_or(|(near, ..)| distance < *near) {
            best = Some((distance, entity, piece));
        }
    }
    best.map(|(_, entity, piece)| (entity, piece))
}

fn set_notice(world: &mut World, body: Entity, text: &str) {
    let notice = next_channel_notice(world.get::<ChannelNotice>(body), text);
    world.entity_mut(body).insert(notice);
}

fn cancel(world: &mut World, body: Entity, text: &str) {
    world.entity_mut(body).remove::<Channel>();
    set_notice(world, body, text);
}

/// `door.use` (key F): a player request. Cancels a door channel in progress; else, next to a
/// closed door, starts one (or opens it at once when its channel takes 0 seconds).
pub(crate) fn use_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "door.use".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some(body) = character_of(world, player) else {
        return refused(world, args, "you have no character");
    };
    if world
        .get::<Health>(body)
        .is_some_and(|health| !health.is_alive())
    {
        return Ok(CommandOutcome::Continue);
    }
    match world.get::<Channel>(body).map(|channel| channel.action) {
        Some(ChannelAction::OpenDoor) => {
            cancel(world, body, "Cancelled");
            return Ok(CommandOutcome::Continue);
        }
        // Another module's channel: its own press handles it.
        Some(_) => return Ok(CommandOutcome::Continue),
        None => {}
    }
    let feet = feet_of(world, body);
    let Some((door, piece)) = door_in_reach(world, feet, false) else {
        return Ok(CommandOutcome::Continue);
    };
    let seconds = world
        .resource::<HiddenDoorsConfig>()
        .door(&piece)
        .map_or(0.0, |door| door.channel_seconds);
    let ticks = ticks_from_seconds(seconds, world.resource::<Time<Fixed>>().timestep());
    if ticks == 0 {
        open_door(world, door);
    } else {
        world
            .entity_mut(body)
            .insert(Channel::start(ChannelAction::OpenDoor, ticks, feet));
    }
    Ok(CommandOutcome::Continue)
}

/// Every machine counts down; where the game is decided, each door channel is interrupted,
/// completed or just counted down.
pub(crate) fn run_channels(world: &mut World) {
    let authority = is_authority(world);
    let mut query = world.query_filtered::<(Entity, &Channel), (
        With<PlayerId>,
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let channels: Vec<(Entity, Channel)> = query
        .iter(world)
        .map(|(entity, channel)| (entity, *channel))
        .filter(|(_, channel)| channel.action == ChannelAction::OpenDoor)
        .collect();
    if channels.is_empty() {
        return;
    }
    let (hurt, attackers) = {
        let events = world.resource::<ChannelEvents>();
        (events.hurt.clone(), events.attackers.clone())
    };
    let tolerance = world.resource::<HiddenDoorsConfig>().cancel_move_metres;
    for (body, mut channel) in channels {
        if !authority {
            // The server's removal ends it; until then the bar stays full.
            if channel.ticks_left > 1 {
                channel.ticks_left -= 1;
                world.entity_mut(body).insert(channel);
            }
            continue;
        }
        let alive = world
            .get::<Health>(body)
            .is_none_or(|health| health.is_alive());
        let feet = feet_of(world, body);
        let closed = door_in_reach(world, feet, false);
        if let Some(reason) = channel_interruption(
            channel.start_xz(),
            feet,
            tolerance,
            alive,
            hurt.contains(&body),
            attackers.contains(&body),
        ) {
            cancel(world, body, reason.notice());
        } else if closed.is_none() {
            let text = if door_in_reach(world, feet, true).is_some() {
                "Cancelled: it is open"
            } else {
                "Cancelled: out of reach"
            };
            cancel(world, body, text);
        } else if channel.ticks_left <= 1 {
            world.entity_mut(body).remove::<Channel>();
            if let Some((door, _)) = closed {
                open_door(world, door);
            }
        } else {
            channel.ticks_left -= 1;
            world.entity_mut(body).insert(channel);
        }
    }
}
