//! A level up, heard by its player only and the same everywhere (`None`: a UI sound; crawler
//! phase 6). Derived from the synced `CharacterProgress::level` of this machine's body, so a
//! replay never repeats it (ids `level/<body>/<level>`). Keyed by body: a new character's body is a
//! new first sight, so logging in at a saved level is silent.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{EffectTime, NetLocalClient, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{CharacterProgress, PlayerId, SoloPlayer, local_player_id};

use crate::ProgressionConfig;

type Bodies<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static PlayerId,
        &'static CharacterProgress,
    ),
    Without<RetiredEntity>,
>;

/// Plays when this machine's body passes the highest level this machine saw it at. The first
/// sight is silent.
pub(crate) fn play_level_sounds(
    bodies: Bodies,
    config: Res<ProgressionConfig>,
    client: Res<NetLocalClient>,
    solo: Res<SoloPlayer>,
    mut heard: Local<HashMap<Entity, u32>>,
    mut sounds: ResMut<SoundEvents>,
) {
    let local = local_player_id(*client, *solo);
    for (entity, name, player, progress) in &bodies {
        if Some(*player) != local {
            continue;
        }
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, progress.level);
            continue;
        };
        if progress.level <= before {
            continue;
        }
        heard.insert(entity, progress.level);
        if let Some(cue) = &config.level_up_sound {
            let id = format!("level/{name}/{}", progress.level);
            sounds.play(cue.event(id, None, EffectTime::Present));
        }
    }
}
