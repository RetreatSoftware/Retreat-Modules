//! A door opening is heard at its piece when its synced `opened` count rises (id
//! `hidden_door/<piece>/<opened>`, so a replay never repeats it). The first sight of a door is
//! silent (a client arriving later does not hear old openings).

use std::collections::HashMap;

use bevy::prelude::*;
use retreat_engine_api::{EffectTime, NetPose, RemoveNetEntity, RetiredEntity, SoundEvents};

use crate::HiddenDoorsConfig;
use crate::door::HiddenDoorState;

/// Live doors on this machine.
type LiveDoors = (Without<RetiredEntity>, Without<RemoveNetEntity>);

/// Every tick on every machine.
pub(crate) fn play_open_sounds(
    doors: Query<(&HiddenDoorState, &NetPose), LiveDoors>,
    config: Res<HiddenDoorsConfig>,
    mut heard: Local<HashMap<String, u32>>,
    mut sounds: ResMut<SoundEvents>,
) {
    for (state, pose) in &doors {
        let Some(before) = heard.get(&state.piece).copied() else {
            heard.insert(state.piece.clone(), state.opened);
            continue;
        };
        if state.opened <= before {
            continue;
        }
        heard.insert(state.piece.clone(), state.opened);
        if let Some(cue) = &config.open_sound {
            let id = format!("hidden_door/{}/{}", state.piece, state.opened);
            sounds.play(cue.event(id, Some(pose.translation), EffectTime::Present));
        }
    }
}
