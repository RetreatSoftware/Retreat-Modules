//! A finished trade, heard by each of the two players, the same everywhere (`None`: a UI sound;
//! crawler phase 6). The swap is decided where the game is decided, so each player hears it from
//! the synced, private [`TradeState::trades_done`] of its own character (ids
//! `trade/<character>/<count>`), so a replay never repeats it. Counted per state entity: a new
//! session's state (after a logout and login) starts at 0 and is a new first sight, which is silent.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{EffectTime, NetLocalClient, SoundEvents};
use retreat_gameplay_api::{SoloPlayer, local_player_id, named_entity, playing_body};

use crate::{DirectTradeConfig, TradeState, trade_state_name};

/// Every tick on every machine: plays when this machine's character's count of finished trades
/// passes the highest this machine saw.
pub(crate) fn play_trade_sounds(world: &mut World, mut heard: Local<HashMap<Entity, u32>>) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let Some((_, playing)) = local.and_then(|player| playing_body(world, player)) else {
        return;
    };
    let Some((entity, done)) = named_entity(world, &trade_state_name(&playing.id))
        .and_then(|entity| Some((entity, world.get::<TradeState>(entity)?.trades_done)))
    else {
        return;
    };
    let Some(before) = heard.insert(entity, done) else {
        return;
    };
    if done <= before {
        heard.insert(entity, before);
        return;
    }
    let Some(cue) = world.resource::<DirectTradeConfig>().done_sound.clone() else {
        return;
    };
    let event = cue.event(
        format!("trade/{}/{done}", playing.id.0),
        None,
        EffectTime::Present,
    );
    world.resource_mut::<SoundEvents>().play(event);
}
