//! The dungeons' fixed entrance portals (decided with the user 2026-11-28, changing the bible's
//! random arrival point): where everyone arrives, the arrival announcements and the short way out.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, NetPose, NetState, NetZoneWide, RemoveNetEntity,
    RetiredEntity,
};
use retreat_gameplay_api::{
    Announcement, CharacterSize, DungeonEntrance, DungeonEntrances, Health, MapMarker, MarkerKind,
    Protection, actor, city_arrival, is_authority, playing_body, refused, route_request,
    send_character_to, ticks_from_seconds,
};
use serde::{Deserialize, Serialize};

use crate::EntryPortalsConfig;
use crate::commands::notice;

/// The text everyone in the dungeon reads when someone arrives (short: it must fit the HUD's text
/// box).
pub const ARRIVAL_TEXT: &str = "Someone arrived at the entrance";

/// On a character that just arrived (shared): it may still leave through the entrance for
/// `ticks_left` more ticks (the user's 5 s, placeholder). Counted on every machine.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct WayOut {
    pub ticks_left: u32,
}

impl NetState for WayOut {
    const ID: &'static str = "entry_portals.way_out";
}

/// On a permanent entrance entity (`entrance_<name>`), where the game is decided.
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct EntranceOf(pub String);

/// On an arrival announcement (`arrival_<n>`), where the game is decided: ticks it has left.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct ArrivalAnnouncement {
    pub ticks_left: u32,
}

/// Numbers the arrival announcements of this machine.
#[derive(Resource, Debug, Default)]
pub(crate) struct ArrivalCount(u64);

/// The entity name of a dungeon entrance: `entrance_<name>`.
pub fn entrance_entity_name(entrance: &DungeonEntrance) -> String {
    format!("entrance_{}", entrance.name)
}

/// Where the game is decided: every dungeon entrance of the loaded map is a permanent entity with
/// the contract's `MapMarker`, sent to the whole dungeon (`NetZoneWide`), so every minimap there
/// shows it.
pub(crate) fn keep_entrances(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let entrances = world.resource::<DungeonEntrances>().0.clone();
    if entrances.is_empty() {
        return;
    }
    let mut query = world.query_filtered::<&EntranceOf, Without<RetiredEntity>>();
    let present: Vec<String> = query.iter(world).map(|of| of.0.clone()).collect();
    for entrance in entrances {
        if present.contains(&entrance.name) {
            continue;
        }
        world.spawn((
            Name::new(entrance_entity_name(&entrance)),
            EntranceOf(entrance.name.clone()),
            NetPose::at(entrance.feet),
            Transform::from_translation(entrance.feet),
            NetZoneWide,
            MapMarker {
                kind: MarkerKind::EntrancePortal,
            },
        ));
    }
}

/// An arrival at `entrance`: announced to everyone in the dungeon for the configured time.
pub(crate) fn announce_arrival(world: &mut World, entrance: &DungeonEntrance) {
    let seconds = world.resource::<EntryPortalsConfig>().announcement_seconds;
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let lifetime = ticks_from_seconds(seconds, timestep);
    if lifetime == 0 {
        return;
    }
    let number = {
        let mut count = world.get_resource_or_insert_with(ArrivalCount::default);
        count.0 += 1;
        count.0
    };
    world.spawn((
        Name::new(format!("arrival_{number}")),
        NetPose::at(entrance.feet),
        Transform::from_translation(entrance.feet),
        NetZoneWide,
        Announcement {
            text: ARRIVAL_TEXT.to_string(),
            ticks_left: lifetime,
        },
        ArrivalAnnouncement {
            ticks_left: lifetime,
        },
    ));
}

/// Where the game is decided: arrival announcements count down and go.
pub(crate) fn age_announcements(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let mut query = world.query_filtered::<(Entity, &ArrivalAnnouncement, &Announcement), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let announcements: Vec<(Entity, ArrivalAnnouncement, Announcement)> = query
        .iter(world)
        .map(|(entity, arrival, announcement)| (entity, *arrival, announcement.clone()))
        .collect();
    for (entity, arrival, mut announcement) in announcements {
        if arrival.ticks_left <= 1 {
            world.entity_mut(entity).insert(RemoveNetEntity);
            continue;
        }
        let ticks_left = arrival.ticks_left - 1;
        announcement.ticks_left = ticks_left;
        world
            .entity_mut(entity)
            .insert((ArrivalAnnouncement { ticks_left }, announcement));
    }
}

/// The entrance whose reach holds `body`'s feet.
pub(crate) fn entrance_at(world: &World, body: Entity) -> Option<DungeonEntrance> {
    let center = world.get::<Transform>(body)?.translation;
    let feet = world.resource::<CharacterSize>().feet(center);
    world.resource::<DungeonEntrances>().near(feet).cloned()
}

/// `portal.leave`: a player request: back to the city through the entrance, only for a character
/// that arrived less than the way-out time ago and stands in it.
pub(crate) fn leave_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "portal.leave".to_string()) {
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
    if world.get::<WayOut>(body).is_none() {
        notice(world, body, "The way out is closed");
        return Ok(CommandOutcome::Continue);
    }
    if entrance_at(world, body).is_none() {
        notice(world, body, "Stand in the entrance to leave");
        return Ok(CommandOutcome::Continue);
    }
    let Some(place) = city_arrival(world, Some(body)) else {
        return Err(args.failure("the map has no home area spawn point to return to"));
    };
    send_character_to(world, body, place);
    world
        .entity_mut(body)
        .remove::<WayOut>()
        .remove::<Protection>();
    notice(world, body, "");
    Ok(CommandOutcome::Continue)
}
