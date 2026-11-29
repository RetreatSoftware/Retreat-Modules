//! A new chat line, heard by the player whose log it reaches, the same everywhere (`None`: a UI
//! sound; crawler phase 6). Derived from the synced, private [`ChatLog`] of this machine's
//! character: each line's serial is its id (`chat/<character>/<serial>`), so a replay or a
//! correction never repeats it. The player's own lines are silent (a line of the world, local or
//! party channel named after the own character, and a whisper it sent); lines from others and
//! `[System]` lines (refusals) sound. Several new lines in one tick sound once.
//!
//! The log is made together with its first line, so "no log yet" counts as nothing heard (serial
//! 0): the first line sounds, also after a logout and login (the log went with the character). A
//! log that already exists the first time a character is seen here (a rejoin) is the baseline and
//! stays silent.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{EffectTime, NetLocalClient, SoundEvents};
use retreat_gameplay_api::{
    CharacterId, PlayingCharacter, SoloPlayer, local_player_id, named_entity, playing_body,
};

use crate::rules::{ChatChannel, ChatLine};
use crate::{ChatConfig, ChatLog, chat_log_name};

/// Whether `line` in the log of the character called `own_name` is one it wrote itself.
fn is_own_line(line: &ChatLine, own_name: &str) -> bool {
    line.outgoing || (line.channel != ChatChannel::System && line.name == own_name)
}

/// Every tick on every machine: plays the newest line of this machine's character's log that it
/// did not write, once, if it is newer than any heard.
pub(crate) fn play_chat_sounds(world: &mut World, mut heard: Local<BTreeMap<CharacterId, u32>>) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let Some((_, playing)) = local.and_then(|player| playing_body(world, player)) else {
        return;
    };
    let log = named_entity(world, &chat_log_name(&playing.id))
        .and_then(|entity| world.get::<ChatLog>(entity).cloned());
    let newest = |log: &ChatLog| log.lines.last().map_or(0, |line| line.serial);
    let Some(before) = heard.get(&playing.id).copied() else {
        heard.insert(playing.id.clone(), log.as_ref().map_or(0, newest));
        return;
    };
    let Some(log) = log else {
        // No log (yet, or again after a logout: logs go with their character): the next log
        // starts from nothing heard.
        heard.insert(playing.id.clone(), 0);
        return;
    };
    heard.insert(playing.id.clone(), newest(&log).max(before));
    let PlayingCharacter { name, id, .. } = playing;
    let received = log
        .lines
        .iter()
        .rev()
        .find(|line| line.serial > before && !is_own_line(line, &name));
    let (Some(line), Some(cue)) = (received, world.resource::<ChatConfig>().line_sound.clone())
    else {
        return;
    };
    let event = cue.event(
        format!("chat/{}/{}", id.0, line.serial),
        None,
        EffectTime::Present,
    );
    world.resource_mut::<SoundEvents>().play(event);
}
