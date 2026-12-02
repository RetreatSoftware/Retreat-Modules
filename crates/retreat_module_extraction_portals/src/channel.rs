//! Extracting by channel (`docs/World_Interactions_Reference.md` in Dungeon-Crawler): standing in
//! an open portal's reach and pressing F (or the panel's button) starts a contract [`Channel`];
//! the trip to the city happens only when it completes.
//!
//! - Starting needs a living character within an open portal's reach (otherwise nothing happens:
//!   no notice, because the entry portals' F shares the key).
//! - Pressing again cancels. Dying, being hit, attacking, moving (`channel_interruption`) or the
//!   portal closing or going out of reach cancel it with a [`ChannelNotice`], and no effect.
//! - [`ExtractionPortalsConfig::channel_seconds`] 0 means no channel: the trip happens at the
//!   press.
//! - Only where the game is decided does a channel complete or cancel; every machine counts the
//!   bar down.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, NetPose, RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    AttackStarted, Channel, ChannelAction, ChannelNotice, CharacterSize, Health, HitApplied,
    PlayerId, actor, channel_interruption, city_arrival, is_authority, next_channel_notice,
    playing_body, refused, route_request, send_character_to, ticks_from_seconds,
};

use crate::{ExtractionPortal, ExtractionPortalsConfig, sounds};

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

/// The open portals as (entity, position, reach), in name order.
fn open_portal_places(world: &mut World) -> Vec<(Entity, Vec3, f32)> {
    crate::open_portals(world)
        .into_iter()
        .map(|(entity, portal, at)| (entity, at, portal.reach))
        .collect()
}

/// Whether `feet` are within the reach of some open portal.
fn in_reach(world: &mut World, feet: Vec3) -> bool {
    open_portal_places(world)
        .iter()
        .any(|(_, at, reach)| at.xz().distance(feet.xz()) <= *reach)
}

fn feet_of(world: &World, body: Entity) -> Vec3 {
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::MAX, |transform| transform.translation);
    world.resource::<CharacterSize>().feet(center)
}

fn set_notice(world: &mut World, body: Entity, text: &str) {
    let notice = next_channel_notice(world.get::<ChannelNotice>(body), text);
    world.entity_mut(body).insert(notice);
}

fn cancel(world: &mut World, body: Entity, text: &str) {
    world.entity_mut(body).remove::<Channel>();
    set_notice(world, body, text);
}

/// The trip to the city: the effect of a completed channel.
fn apply_extraction(world: &mut World, body: Entity) {
    let Some(place) = city_arrival(world, Some(body)) else {
        error!("extraction_portals: the map has no home area spawn point to return to");
        return;
    };
    send_character_to(world, body, place);
    sounds::count_extraction(world, body, place.feet);
}

/// `extraction.use` (key F): a player request. Cancels a channel in progress; else, in an open
/// portal's reach, starts one (or extracts at once when the channel takes 0 seconds).
pub(crate) fn use_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "extraction.use".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    if world
        .get::<Health>(body)
        .is_some_and(|health| !health.is_alive())
    {
        return Ok(CommandOutcome::Continue);
    }
    if world
        .get::<Channel>(body)
        .is_some_and(|channel| channel.action == ChannelAction::Extract)
    {
        cancel(world, body, "Cancelled");
        return Ok(CommandOutcome::Continue);
    }
    let feet = feet_of(world, body);
    if !in_reach(world, feet) {
        return Ok(CommandOutcome::Continue);
    }
    let seconds = world.resource::<ExtractionPortalsConfig>().channel_seconds;
    let ticks = ticks_from_seconds(seconds, world.resource::<Time<Fixed>>().timestep());
    if ticks == 0 {
        apply_extraction(world, body);
    } else {
        world
            .entity_mut(body)
            .insert(Channel::start(ChannelAction::Extract, ticks, feet));
    }
    Ok(CommandOutcome::Continue)
}

/// Every machine counts down; where the game is decided, each extraction channel is interrupted,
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
        .filter(|(_, channel)| channel.action == ChannelAction::Extract)
        .collect();
    let (hurt, attackers) = {
        let events = world.resource::<ChannelEvents>();
        (events.hurt.clone(), events.attackers.clone())
    };
    let tolerance = world
        .resource::<ExtractionPortalsConfig>()
        .cancel_move_metres;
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
        if let Some(reason) = channel_interruption(
            channel.start_xz(),
            feet,
            tolerance,
            alive,
            hurt.contains(&body),
            attackers.contains(&body),
        ) {
            cancel(world, body, reason.notice());
        } else if !in_reach(world, feet) {
            cancel(world, body, "Cancelled: the portal closed");
        } else if channel.ticks_left <= 1 {
            world.entity_mut(body).remove::<Channel>();
            apply_extraction(world, body);
        } else {
            channel.ticks_left -= 1;
            world.entity_mut(body).insert(channel);
        }
    }
}

/// The "Extraction" panel shows while this machine's character stands in an open portal's reach.
/// Render only.
pub(crate) fn show_panel(world: &mut World) {
    use retreat_engine_api::{NetLocalClient, UiPanels};
    use retreat_gameplay_api::{SoloPlayer, local_player_id};
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let size = *world.resource::<CharacterSize>();
    let near = player
        .and_then(|player| playing_body(world, player))
        .and_then(|(body, _)| Some(size.feet(world.get::<Transform>(body)?.translation)))
        .is_some_and(|feet| {
            let mut portals = world.query_filtered::<(&ExtractionPortal, &NetPose), (
                Without<RetiredEntity>,
                Without<RemoveNetEntity>,
            )>();
            portals
                .iter(world)
                .any(|(portal, pose)| pose.translation.xz().distance(feet.xz()) <= portal.reach)
        });
    if world.resource::<UiPanels>().is_visible(crate::PANEL) != near {
        world
            .resource_mut::<UiPanels>()
            .set_visible(crate::PANEL, near)
            .expect("registered");
    }
}
