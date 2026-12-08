//! Each tick: reads this machine's situation, picks the mood and fades the loops.

use bevy::prelude::*;
use retreat_engine_api::{NetLocalClient, NetReplaying, RetiredEntity, SoundPlayback};
use retreat_gameplay_api::{
    Fighting, InArea, MapAreas, SoloPlayer, SoundCue, local_player_id, playing_body,
    ticks_from_seconds,
};

use crate::mood::{Situation, fade_towards, next_mood};
use crate::{MusicConfig, MusicState};

/// A music or ambience loop: its cue and how far it has faded in (0 to 1).
#[derive(Component, Debug, Clone, PartialEq)]
pub(crate) struct Loop {
    cue: SoundCue,
    level: f32,
}

/// `music/city` for `sounds/music/city.wav`.
fn loop_name(layer: &str, cue: &SoundCue) -> String {
    let file = cue.path.rsplit('/').next().unwrap_or(&cue.path);
    let stem = file.split('.').next().unwrap_or(file);
    format!("{layer}/{stem}")
}

fn situation(world: &mut World, combat_radius: f32) -> Situation {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        world
            .get_resource::<SoloPlayer>()
            .copied()
            .unwrap_or_default(),
    );
    let Some((body, _)) = player.and_then(|player| playing_body(world, player)) else {
        return Situation::NoCharacter;
    };
    let safe = world
        .get::<InArea>(body)
        .and_then(|area| world.get_resource::<MapAreas>()?.get(&area.0.0))
        .is_none_or(|area| area.rules.safe);
    if safe {
        return Situation::SafeArea;
    }
    let Some(here) = world.get::<Transform>(body).map(|at| at.translation) else {
        return Situation::Danger { fight: None };
    };
    let fight = world
        .query_filtered::<(&Fighting, &Transform), Without<RetiredEntity>>()
        .iter(world)
        .filter(|(_, at)| at.translation.distance(here) <= combat_radius)
        .map(|(fighting, _)| fighting.boss_music)
        // `true` (a boss) wins over `false`.
        .max();
    Situation::Danger { fight }
}

pub(crate) fn play_music(world: &mut World) {
    if world.resource::<NetReplaying>().0 {
        return;
    }
    let config = world.resource::<MusicConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let now = situation(world, config.combat_radius);
    let hold = ticks_from_seconds(config.hold_seconds, timestep);
    let mut state = *world.resource::<MusicState>();
    state.mood = next_mood(state.mood, now, hold);
    *world.resource_mut::<MusicState>() = state;

    let mut wanted: Vec<(String, SoundCue)> = Vec::new();
    if let Some(cue) = config.music(state.mood.mood) {
        wanted.push((loop_name("music", cue), cue.clone()));
    }
    if let Some(cue) = config.ambience(state.mood.mood) {
        wanted.push((loop_name("ambience", cue), cue.clone()));
    }
    let step = 1.0 / ticks_from_seconds(config.fade_seconds, timestep).max(1) as f32;
    let volume = if state.enabled { state.volume } else { 0.0 };

    let mut playing = world.query::<(Entity, &Name, &mut Loop, &mut SoundPlayback)>();
    let mut finished = Vec::new();
    let mut names = Vec::new();
    for (entity, name, mut fading, mut sound) in playing.iter_mut(world) {
        let is_wanted = wanted.iter().any(|(wanted, _)| wanted == name.as_str());
        fading.level = fade_towards(fading.level, if is_wanted { 1.0 } else { 0.0 }, step);
        // Written every tick even when unchanged: the engine applies a volume to the audio sink
        // when it changes, and the sink may appear only after a slow load.
        sound.volume = fading.cue.volume * fading.level * volume;
        if fading.level <= 0.0 && !is_wanted {
            finished.push(entity);
        }
        names.push(name.as_str().to_string());
    }
    for entity in finished {
        world.despawn(entity);
    }
    for (name, cue) in wanted {
        if names.contains(&name) {
            continue;
        }
        let sound = SoundPlayback {
            volume: 0.0,
            looping: true,
            ..SoundPlayback::effect(cue.path.clone())
        };
        world.spawn((Name::new(name), Loop { cue, level: 0.0 }, sound));
    }
}
