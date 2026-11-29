//! A trip through a portal (entering a dungeon, leaving by its entrance), heard where the
//! character arrives (crawler phase 6): the traveller's camera is there. Trips are decided where
//! the game is decided, so machines hear them from the synced [`PortalTrips`] of the body (ids
//! `portal/<body>/<trip>`); the place is kept in the state because the body is only teleported in
//! the physics step.
//!
//! **Limit:** a client that did not see the body before the trip (one in the area it arrives in:
//! interest zones) first sees it with the count already risen, which is a silent first sight; so
//! in practice the traveller (and the machine where the game is decided) hears it.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{NetInputQueue, NetLocalClient, NetState, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{PlayerId, PlayingCharacter, event_time};
use serde::{Deserialize, Serialize};

use crate::EntryPortalsConfig;

/// On every playing body (shared, given at 0 where the game is decided): its portal trips so far
/// and where the last one arrived (feet).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct PortalTrips {
    pub trips: u32,
    pub last_arrival: Vec3,
}

impl NetState for PortalTrips {
    const ID: &'static str = "entry_portals.trips";
}

/// Counts a trip of `body` arriving at `feet` (in the command that sends it).
pub(crate) fn count_trip(world: &mut World, body: Entity, feet: Vec3) {
    let trips = world
        .get::<PortalTrips>(body)
        .map_or(0, |counted| counted.trips);
    world.entity_mut(body).insert(PortalTrips {
        trips: trips + 1,
        last_arrival: feet,
    });
}

type Uncounted = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<PortalTrips>,
    Without<RetiredEntity>,
);

/// Where the game is decided (`NetInputQueue::accepting` false, the contract's `is_authority`):
/// every playing body starts at 0 trips, so its first trip is a rise every machine hears.
pub(crate) fn attach_trips(
    bodies: Query<Entity, Uncounted>,
    queue: Res<NetInputQueue>,
    mut commands: Commands,
) {
    if queue.accepting {
        return;
    }
    for body in &bodies {
        commands.entity(body).insert(PortalTrips::default());
    }
}

type Travellers<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static PlayerId,
        &'static PortalTrips,
    ),
    Without<RetiredEntity>,
>;

/// Plays when a body's trip count passes the highest this machine saw. The first sight is silent.
pub(crate) fn play_trip_sounds(
    bodies: Travellers,
    config: Res<EntryPortalsConfig>,
    client: Res<NetLocalClient>,
    mut heard: Local<HashMap<Entity, u32>>,
    mut sounds: ResMut<SoundEvents>,
) {
    for (entity, name, player, trips) in &bodies {
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, trips.trips);
            continue;
        };
        if trips.trips <= before {
            continue;
        }
        heard.insert(entity, trips.trips);
        if let Some(cue) = &config.portal_sound {
            let id = format!("portal/{name}/{}", trips.trips);
            let time = event_time(*client, *player);
            sounds.play(cue.event(id, Some(trips.last_arrival), time));
        }
    }
}
