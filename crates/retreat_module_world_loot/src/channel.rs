//! Looting by channel (`docs/World_Interactions_Reference.md` in Dungeon-Crawler, the user's rule
//! 2026-12-02: every world interactable outside a safe zone): pressing F (`loot.use`) or the
//! panel's button next to a pile starts a contract [`Channel`]; the window opens only when it
//! completes. Piles inside a safe area open at once.
//!
//! - Seconds by what the pile is (`WorldLootConfig`): a chest, a drop, a corpse.
//! - Pressing again, dying, a hit, an attack, moving, or the pile going, leaving reach or being
//!   taken by someone else cancels it with a [`ChannelNotice`] and no effect.
//! - Only where the game is decided does a channel complete or cancel; every machine counts the
//!   bar down.

use bevy::prelude::*;
use retreat_engine_api::{NetPose, RemoveNetEntity, RetiredEntity};
use retreat_gameplay_api::{
    AttackStarted, Channel, ChannelAction, ChannelNotice, CharacterSize, Health, HitApplied,
    LootLook, LootPile, MapAreas, PlayerId, PlayingCharacter, channel_interruption, is_authority,
    next_channel_notice, ticks_from_seconds,
};

use crate::WorldLootConfig;
use crate::commands::{open_now, pile_in_reach};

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

/// Ticks the channel for `pile` takes: 0 inside a safe area (the pile opens at the press).
pub(crate) fn channel_ticks(world: &World, pile: Entity) -> u32 {
    let at = world
        .get::<NetPose>(pile)
        .map_or(Vec3::ZERO, |pose| pose.translation);
    let safe = world
        .resource::<MapAreas>()
        .at(at)
        .is_some_and(|area| area.rules.safe);
    if safe {
        return 0;
    }
    let config = world.resource::<WorldLootConfig>();
    let seconds = match world.get::<LootPile>(pile).map(|pile| pile.look) {
        Some(LootLook::Chest) => config.chest_seconds,
        Some(LootLook::Drop) => config.drop_seconds,
        Some(LootLook::Corpse) => config.corpse_seconds,
        None => 0.0,
    };
    ticks_from_seconds(seconds, world.resource::<Time<Fixed>>().timestep())
}

fn set_notice(world: &mut World, body: Entity, text: &str) {
    let notice = next_channel_notice(world.get::<ChannelNotice>(body), text);
    world.entity_mut(body).insert(notice);
}

/// Ends the loot channel of `body` with no effect and tells why.
pub(crate) fn cancel(world: &mut World, body: Entity, text: &str) {
    world.entity_mut(body).remove::<Channel>();
    set_notice(world, body, text);
}

/// Whether `body` is channeling a loot pile.
pub(crate) fn is_channeling(world: &World, body: Entity) -> bool {
    world
        .get::<Channel>(body)
        .is_some_and(|channel| channel.action == ChannelAction::OpenLoot)
}

/// Starts the loot channel of `body`, standing at `feet`.
pub(crate) fn begin(world: &mut World, body: Entity, ticks: u32, feet: Vec3) {
    world
        .entity_mut(body)
        .insert(Channel::start(ChannelAction::OpenLoot, ticks, feet));
}

/// Every machine counts down; where the game is decided, each loot channel is interrupted,
/// completed or just counted down.
pub(crate) fn run_channels(world: &mut World) {
    let authority = is_authority(world);
    let mut query = world.query_filtered::<(Entity, &Channel), (
        With<PlayerId>,
        With<PlayingCharacter>,
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let channels: Vec<(Entity, Channel)> = query
        .iter(world)
        .map(|(entity, channel)| (entity, *channel))
        .filter(|(_, channel)| channel.action == ChannelAction::OpenLoot)
        .collect();
    let (hurt, attackers) = {
        let events = world.resource::<ChannelEvents>();
        (events.hurt.clone(), events.attackers.clone())
    };
    let tolerance = world.resource::<WorldLootConfig>().cancel_move_metres;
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
        let pile = pile_in_reach(world, body);
        if let Some(reason) = channel_interruption(
            channel.start_xz(),
            feet,
            tolerance,
            alive,
            hurt.contains(&body),
            attackers.contains(&body),
        ) {
            cancel(world, body, reason.notice());
        } else if pile.is_none() {
            cancel(world, body, "Cancelled: it is gone");
        } else if pile
            .and_then(|pile| world.get::<LootPile>(pile))
            .is_some_and(|pile| pile.opened_by.is_some())
        {
            cancel(world, body, "Cancelled: taken by someone");
        } else if channel.ticks_left <= 1 {
            world.entity_mut(body).remove::<Channel>();
            if let Some(pile) = pile {
                open_now(world, body, pile);
            }
        } else {
            channel.ticks_left -= 1;
            world.entity_mut(body).insert(channel);
        }
    }
}
