//! Hits, blocks and deaths, heard from where they happen (crawler phase 6, decided 2026-11-28).
//!
//! Hits are decided only where the game is decided, so every machine hears them from the synced
//! [`CombatSoundCounts`] of the entity concerned (rule of the Retreat-Modules CLAUDE.md "Sounds"
//! bullet): the counts rise in `apply_hits`, the ids are `<what>/<entity name>/<count>`, so a
//! replay or a correction never repeats a sound.
//!
//! **Deaths:** the dead leave the place of death in the tick they die: the `monsters` module
//! retires a dead monster, and `death_return` sends a dead player home (its new area changes its
//! interest zone), so a count on the victim may never reach the clients that saw the death. A death
//! with a killer is therefore heard from the **killer** (`kills`, the place in `last_kill_at`); a
//! player victim also counts its own death (`deaths`, the place in `last_death_at`), which its own
//! machine plays everywhere (`None`: its camera leaves with the body), and the killer's count skips
//! that machine (`last_kill_victim`). A death without a killer is heard from the victim's count
//! everywhere it arrives (`last_death_heard_by_all`). Limit: a monster killed by the world, or a
//! player killed by the world, may be heard only where the game is decided and by that player.
//!
//! **Ids** are `<what>/<entity name>/<count>`; a new entity with an old name (a monster that came
//! back) starts at 1 again, which is fine while it comes back later than the engine's 16 s memory of
//! ids.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{
    EffectTime, NetInputQueue, NetLocalClient, NetState, RetiredEntity, SoundEvents,
};
use retreat_gameplay_api::{
    CombatFaction, Health, PlayerId, SoloPlayer, SoundCue, event_time, local_player_id,
};
use serde::{Deserialize, Serialize};

use crate::CrawlerHealthConfig;

/// On every entity that can be hit (shared, given where the game is decided before its first
/// hit): how many judged hits it took, blocked, and the deaths and kills that are heard from it.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct CombatSoundCounts {
    /// Hits that took hit points without killing.
    pub hits: u32,
    /// Hits a raised guard stopped.
    pub blocks: u32,
    /// Its own deaths (players, and anything killed without a killer).
    pub deaths: u32,
    /// Where its last death happened.
    pub last_death_at: Vec3,
    /// Whether every machine plays its last death (no killer carried it); else only its own player.
    pub last_death_heard_by_all: bool,
    /// What it killed.
    pub kills: u32,
    /// Where its last kill happened.
    pub last_kill_at: Vec3,
    /// The player id of its last victim, if a player: that machine hears its own death instead.
    pub last_kill_victim: Option<u32>,
}

impl NetState for CombatSoundCounts {
    const ID: &'static str = "crawler_health.sound_counts";
}

type Uncounted = (
    With<Health>,
    With<CombatFaction>,
    Without<CombatSoundCounts>,
    Without<RetiredEntity>,
);

/// Where the game is decided (`NetInputQueue::accepting` is false there, the contract's
/// `is_authority`): every entity that can be hit gets its counts at 0 before its first hit, so the
/// first hit is a rise every machine hears. Clients take the counts from the server.
pub(crate) fn attach_sound_counts(
    entities: Query<Entity, Uncounted>,
    queue: Res<NetInputQueue>,
    mut commands: Commands,
) {
    if queue.accepting {
        return;
    }
    for entity in &entities {
        commands.entity(entity).insert(CombatSoundCounts::default());
    }
}

type Counted<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static CombatSoundCounts,
        &'static Transform,
        Option<&'static PlayerId>,
    ),
    Without<RetiredEntity>,
>;

/// When this machine plays a sound of `entity`: a player's as `event_time` says; anything else
/// (a monster) is drawn in the server's past on a client.
fn time_of(client: NetLocalClient, player: Option<&PlayerId>) -> EffectTime {
    match player {
        Some(player) => event_time(client, *player),
        None if client.0.is_some() => EffectTime::RemoteView,
        None => EffectTime::Present,
    }
}

/// Plays every count that passed the highest this machine saw. The first sight of an entity is
/// silent (it may be old); a rewound count is not heard again.
pub(crate) fn play_combat_sounds(
    entities: Counted,
    config: Res<CrawlerHealthConfig>,
    client: Res<NetLocalClient>,
    solo: Res<SoloPlayer>,
    mut heard: Local<HashMap<Entity, CombatSoundCounts>>,
    mut sounds: ResMut<SoundEvents>,
) {
    let local = local_player_id(*client, *solo);
    for (entity, name, counts, transform, player) in &entities {
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, *counts);
            continue;
        };
        let time = time_of(*client, player);
        let mut play = |cue: &Option<SoundCue>, what: &str, count: u32, at: Option<Vec3>| {
            if let Some(cue) = cue {
                let id = format!("{what}/{name}/{count}");
                sounds.play(cue.event(id, at, time));
            }
        };
        let here = Some(transform.translation);
        if counts.hits > before.hits {
            play(&config.hit_sound, "hit", counts.hits, here);
        }
        if counts.blocks > before.blocks {
            play(&config.block_sound, "block", counts.blocks, here);
        }
        if counts.deaths > before.deaths {
            let own = player.is_some() && player.copied() == local;
            if own {
                play(&config.death_sound, "death", counts.deaths, None);
            } else if counts.last_death_heard_by_all {
                let at = Some(counts.last_death_at);
                play(&config.death_sound, "death", counts.deaths, at);
            }
        }
        let victim_here = counts
            .last_kill_victim
            .is_some_and(|victim| local.is_some_and(|local| local.0 == victim));
        if counts.kills > before.kills && !victim_here {
            let at = Some(counts.last_kill_at);
            play(&config.death_sound, "kill", counts.kills, at);
        }
        heard.insert(
            entity,
            CombatSoundCounts {
                hits: counts.hits.max(before.hits),
                blocks: counts.blocks.max(before.blocks),
                deaths: counts.deaths.max(before.deaths),
                kills: counts.kills.max(before.kills),
                ..*counts
            },
        );
    }
}
