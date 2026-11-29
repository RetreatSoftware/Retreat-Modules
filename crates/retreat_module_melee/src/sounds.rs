//! Swings, heard from the swinger (crawler phase 6). Derived from the synced swing count in
//! [`MeleeState`]: this machine predicts its own and learns of the others' when their state
//! arrives, so a replay or a correction never repeats a swing (ids `swing/<body>/<count>`).

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{NetLocalClient, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{PlayerId, event_time};

use crate::MeleeConfig;
use crate::state::MeleeState;

type Swingers<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static PlayerId,
        &'static MeleeState,
    ),
    Without<RetiredEntity>,
>;

/// Plays when a body's swing count passes the highest this machine saw. The first sight is
/// silent (it may be old).
pub(crate) fn play_swing_sounds(
    bodies: Swingers,
    config: Res<MeleeConfig>,
    client: Res<NetLocalClient>,
    mut heard: Local<HashMap<Entity, u32>>,
    mut sounds: ResMut<SoundEvents>,
) {
    for (entity, name, player, state) in &bodies {
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, state.swings);
            continue;
        };
        if state.swings <= before {
            continue;
        }
        heard.insert(entity, state.swings);
        if let Some(cue) = &config.swing_sound {
            let id = format!("swing/{name}/{}", state.swings);
            let time = event_time(*client, *player);
            sounds.play(cue.event(id, Some(state.last_origin), time));
        }
    }
}
