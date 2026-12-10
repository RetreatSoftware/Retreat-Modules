//! The timed interaction of the entry portals ("channel", `docs/World_Interactions_Reference.md`
//! in Dungeon-Crawler): pressing F (or the panel's button) in a city portal or in a dungeon
//! entrance starts a contract [`Channel`] on the body; the trip happens only when it completes.
//!
//! - Starting checks the same rules the old instant trip checked (level, place, way out open).
//! - **Completing checks again** what can change meanwhile (still in the portal, level) but not the
//!   way out: a leave channel started while `WayOut` lasted completes even if `WayOut` ends first.
//! - Interruptions (`channel_interruption`: died, hit, attacked, moved) and pressing again cancel
//!   it with no effect and a [`ChannelNotice`].
//! - Zero seconds in the config means no channel: the trip happens at the press.
//! - Only where the game is decided does a channel complete or cancel; every machine counts the
//!   bar down.

use bevy::prelude::*;
use retreat_engine_api::RetiredEntity;
use retreat_gameplay_api::{
    AttackStarted, Channel, ChannelAction, ChannelNotice, CharacterSize, Health, HitApplied,
    channel_interruption, is_authority, next_channel_notice, ticks_from_seconds,
};

use crate::EntryPortalsConfig;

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

/// Whether `action` belongs to this module.
fn is_entry_action(action: ChannelAction) -> bool {
    matches!(
        action,
        ChannelAction::EnterDungeon | ChannelAction::LeaveEntrance
    )
}

/// Shows `text` as the channel notice of `body`.
pub(crate) fn set_notice(world: &mut World, body: Entity, text: &str) {
    let notice = next_channel_notice(world.get::<ChannelNotice>(body), text);
    world.entity_mut(body).insert(notice);
}

/// Ticks a channel of `action` takes (0: no channel, the trip happens at the press).
pub(crate) fn channel_ticks(world: &World, action: ChannelAction) -> u32 {
    let config = world.resource::<EntryPortalsConfig>();
    let seconds = match action {
        ChannelAction::EnterDungeon => config.enter_seconds,
        ChannelAction::LeaveEntrance => config.leave_seconds,
        ChannelAction::Extract | ChannelAction::OpenLoot | ChannelAction::OpenDoor => 0.0,
    };
    ticks_from_seconds(seconds, world.resource::<Time<Fixed>>().timestep())
}

/// The channel of `body` if it is one of this module's.
pub(crate) fn current(world: &World, body: Entity) -> Option<Channel> {
    world
        .get::<Channel>(body)
        .copied()
        .filter(|channel| is_entry_action(channel.action))
}

/// Starts the channel of `action` for `body` standing at `feet`.
pub(crate) fn begin(
    world: &mut World,
    body: Entity,
    action: ChannelAction,
    ticks: u32,
    feet: Vec3,
) {
    world
        .entity_mut(body)
        .insert(Channel::start(action, ticks, feet));
}

/// Ends the channel of `body` with no effect and tells why.
pub(crate) fn cancel(world: &mut World, body: Entity, text: &str) {
    world.entity_mut(body).remove::<Channel>();
    set_notice(world, body, text);
}

/// Every machine counts down; where the game is decided, each channel of this module is
/// interrupted, completed or just counted down.
pub(crate) fn run_channels(world: &mut World) {
    let authority = is_authority(world);
    let mut query = world.query_filtered::<(Entity, &Channel), Without<RetiredEntity>>();
    let channels: Vec<(Entity, Channel)> = query
        .iter(world)
        .map(|(entity, channel)| (entity, *channel))
        .filter(|(_, channel)| is_entry_action(channel.action))
        .collect();
    let (hurt, attackers) = {
        let events = world.resource::<ChannelEvents>();
        (events.hurt.clone(), events.attackers.clone())
    };
    let tolerance = world.resource::<EntryPortalsConfig>().cancel_move_metres;
    let size = *world.resource::<CharacterSize>();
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
        let feet = world
            .get::<Transform>(body)
            .map_or(Vec3::MAX, |transform| size.feet(transform.translation));
        if let Some(reason) = channel_interruption(
            channel.start_xz(),
            feet,
            tolerance,
            alive,
            hurt.contains(&body),
            attackers.contains(&body),
        ) {
            cancel(world, body, reason.notice());
        } else if channel.ticks_left <= 1 {
            world.entity_mut(body).remove::<Channel>();
            crate::commands::complete(world, body, channel.action);
        } else {
            channel.ticks_left -= 1;
            world.entity_mut(body).insert(channel);
        }
    }
}
