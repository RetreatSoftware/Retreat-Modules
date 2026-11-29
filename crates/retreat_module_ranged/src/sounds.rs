//! Bow shots and staff bolts, heard from the shooter (crawler phase 6). Derived from the synced
//! counts in [`RangedState`] (`shots`, and `bolts` among them): this machine predicts its own and
//! learns of the others' when their state arrives, so a replay never repeats a shot (ids
//! `bow/<body>/<shot>`, `bolt/<body>/<shot>`).

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{NetLocalClient, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{PlayerId, event_time};

use crate::{RangedConfig, RangedState};

type Shooters<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static PlayerId,
        &'static RangedState,
        &'static Transform,
    ),
    Without<RetiredEntity>,
>;

/// Plays when a body's shot count passes the highest this machine saw: a bolt when the bolt count
/// rose with it, else an arrow. The first sight is silent (it may be old).
pub(crate) fn play_shot_sounds(
    bodies: Shooters,
    config: Res<RangedConfig>,
    client: Res<NetLocalClient>,
    mut heard: Local<HashMap<Entity, (u32, u32)>>,
    mut sounds: ResMut<SoundEvents>,
) {
    for (entity, name, player, state, transform) in &bodies {
        let now = (state.shots, state.bolts);
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, now);
            continue;
        };
        if now.0 <= before.0 {
            continue;
        }
        heard.insert(entity, (now.0, now.1.max(before.1)));
        let (cue, what) = if now.1 > before.1 {
            (&config.bolt_sound, "bolt")
        } else {
            (&config.bow_sound, "bow")
        };
        if let Some(cue) = cue {
            let id = format!("{what}/{name}/{}", now.0);
            let time = event_time(*client, *player);
            sounds.play(cue.event(id, Some(transform.translation), time));
        }
    }
}
