//! An extraction, heard where the character arrives in the city (crawler phase 6): the
//! traveller's camera goes there with it. Extractions are decided where the game is decided, so
//! machines hear them from the synced [`Extractions`] of the body (ids
//! `extraction/<body>/<count>`); the place is kept in the state because the body is only
//! teleported in the physics step.
//!
//! **Limit:** a client that did not see the body before the trip (one in the area it arrives in:
//! interest zones) first sees it with the count already risen, which is a silent first sight; so
//! in practice the traveller (and the machine where the game is decided) hears it.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{NetInputQueue, NetLocalClient, NetState, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{PlayerId, PlayingCharacter, event_time};
use serde::{Deserialize, Serialize};

use crate::ExtractionPortalsConfig;

/// On every playing body (shared, given at 0 where the game is decided): its extractions so far
/// and where the last one arrived (feet).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct Extractions {
    pub count: u32,
    pub last_arrival: Vec3,
}

impl NetState for Extractions {
    const ID: &'static str = "extraction_portals.extractions";
}

/// Counts an extraction of `body` arriving at `feet`.
pub(crate) fn count_extraction(world: &mut World, body: Entity, feet: Vec3) {
    let count = world
        .get::<Extractions>(body)
        .map_or(0, |counted| counted.count);
    world.entity_mut(body).insert(Extractions {
        count: count + 1,
        last_arrival: feet,
    });
}

type Uncounted = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<Extractions>,
    Without<RetiredEntity>,
);

/// Where the game is decided (`NetInputQueue::accepting` false, the contract's `is_authority`):
/// every playing body starts at 0, so its first extraction is a rise every machine hears.
pub(crate) fn attach_extractions(
    bodies: Query<Entity, Uncounted>,
    queue: Res<NetInputQueue>,
    mut commands: Commands,
) {
    if queue.accepting {
        return;
    }
    for body in &bodies {
        commands.entity(body).insert(Extractions::default());
    }
}

type Extracted<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static PlayerId,
        &'static Extractions,
    ),
    Without<RetiredEntity>,
>;

/// Plays when a body's extraction count passes the highest this machine saw. The first sight is
/// silent.
pub(crate) fn play_extraction_sounds(
    bodies: Extracted,
    config: Res<ExtractionPortalsConfig>,
    client: Res<NetLocalClient>,
    mut heard: Local<HashMap<Entity, u32>>,
    mut sounds: ResMut<SoundEvents>,
) {
    for (entity, name, player, extractions) in &bodies {
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, extractions.count);
            continue;
        };
        if extractions.count <= before {
            continue;
        }
        heard.insert(entity, extractions.count);
        if let Some(cue) = &config.extraction_sound {
            let id = format!("extraction/{name}/{}", extractions.count);
            let time = event_time(*client, *player);
            sounds.play(cue.event(id, Some(extractions.last_arrival), time));
        }
    }
}
