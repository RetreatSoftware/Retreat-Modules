//! A monster kind's own sounds (Dungeon-Crawler's giant rat, 2026-12-03): the bite's telegraph
//! and snap, a hurt cry and idle chitters, each opt-in on [`crate::MonsterSounds`] (all silent by
//! default, so kinds without sounds are unchanged).
//!
//! Every machine hears them from shared state only (the Retreat-Modules `CLAUDE.md` "Sounds"
//! rule): the [`crate::Monster`] it receives, once per id, ids from synced counters, so a replay or
//! a correction never repeats one:
//! - **Bite telegraph** (`bite_windup`): while the monster is in `Mode::Windup`, under the number of
//!   the swing that wind-up leads to (`swings + 1`), so it starts on the wind-up's first tick seen.
//! - **Bite** (`bite`): when `Monster::swings` rises, which is the tick the server applies the
//!   damage (the end of the wind-up), so the snap lands on the hit whatever the wind-up's length.
//!   Two cues rather than one file timed to the clip (decided 2026-12-03): a timed file would drift
//!   from the damage tick if a kind's wind-up changed, and a client first seeing a monster mid
//!   wind-up would hear it from the start.
//! - **Hurt** (`hurt`): when `Monster::hurts` rises: a hit that took points without killing
//!   (counted where the game is decided, `life::reward_deaths`). The death stays the health
//!   module's death sound; the impact stays its hit sound (this is the creature's cry on top).
//! - **Idle chitters** (`idle`, variants): when `Monster::chitters` rises. Where the game is
//!   decided, [`count_chitters`] counts the ticks a monster stays idle or walks home
//!   ([`chitters_while`]; never while noticing, chasing or attacking) and raises the count after
//!   [`chitter_gap_ticks`] (its kind's `idle_every_seconds`, 75% to 125%, from a hash of its name
//!   and count, so rats near each other do not chitter in step); the variant is
//!   [`chitter_variant`] of the same name and count, the same on every machine. Heard only within
//!   `idle_reach` metres.
//!
//! - **Notice** (`notice`): when a living monster that was resting or walking home fights
//!   ([`crate::is_fighting`]).
//! - **Death** (`death`): when a monster seen alive is dead. A kind that leaves the tick it dies
//!   (`death_seconds` 0) is gone before it can be heard.
//!
//! - **Special** (`MonsterSounds::specials[Monster::special]`: `start`, `hit`, `cue`): the start
//!   while the monster is in `Mode::Special`, under the number of the special it leads to
//!   (`specials + 1`), and the hit when `Monster::specials` rises (the tick the server applies its
//!   first damage), the same two-cue rule as the bite (2026-12-06, the Ironclaw Mole's burrow and
//!   eruption). Each special of a kind has its own cues, picked by the shared `Monster::special`
//!   index (2026-12-07, the Crystal Behemoth's three specials).
//!
//! The first sight of a monster is silent (its counts may be old). Ids:
//! `monster_<what>/<entity name>/<count>`.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{
    EffectTime, NetLocalClient, NetReplaying, RetiredEntity, SoundEvents, SoundPosition,
};
use retreat_gameplay_api::{Health, is_authority, ticks_from_seconds};

use crate::brain::{Brain, Mode};
use crate::{Monster, MonstersConfig, is_fighting};

/// What this machine last heard of one monster.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct MonsterSoundMemory {
    pub swings: u32,
    pub hurts: u32,
    pub chitters: u32,
    /// The swing number whose wind-up telegraph was heard (or would have been: the first sight).
    pub windup_of: u32,
    pub specials: u32,
    /// The special number whose start was heard (or would have been: the first sight).
    pub special_of: u32,
    /// Ticks this machine has seen the special `special_of` running (0 on its first tick seen).
    pub special_ticks: u32,
    /// The special number whose inner cue was heard (or would have been: the first sight).
    pub special_cue_of: u32,
    pub alive: bool,
    pub fighting: bool,
    /// Alert cries heard from this monster (their ids).
    pub notices: u32,
}

/// One sound of a monster, with the count its id carries.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MonsterSound {
    BiteWindup(u32),
    Bite(u32),
    Hurt(u32),
    Chitter(u32),
    /// A special's start, under the number of the special it leads to.
    SpecialStart(u32),
    /// A special landing.
    SpecialHit(u32),
    /// The cue inside a special (`MonsterSounds::special_cue`), under the special's number.
    SpecialCue(u32),
    /// The alert cry, under this machine's count of them.
    Notice(u32),
    Death,
}

impl MonsterSound {
    /// The id's first part (`monster_<what>`).
    pub fn what(self) -> &'static str {
        match self {
            MonsterSound::BiteWindup(_) => "monster_bite_windup",
            MonsterSound::Bite(_) => "monster_bite",
            MonsterSound::Hurt(_) => "monster_hurt",
            MonsterSound::Chitter(_) => "monster_idle",
            MonsterSound::SpecialStart(_) => "monster_special_start",
            MonsterSound::SpecialHit(_) => "monster_special_hit",
            MonsterSound::SpecialCue(_) => "monster_special_cue",
            MonsterSound::Notice(_) => "monster_notice",
            MonsterSound::Death => "monster_death",
        }
    }

    pub fn count(self) -> u32 {
        match self {
            MonsterSound::BiteWindup(count)
            | MonsterSound::Bite(count)
            | MonsterSound::Hurt(count)
            | MonsterSound::Chitter(count)
            | MonsterSound::SpecialStart(count)
            | MonsterSound::SpecialHit(count)
            | MonsterSound::SpecialCue(count)
            | MonsterSound::Notice(count) => count,
            MonsterSound::Death => 1,
        }
    }
}

/// The sounds due for `monster` given what was heard before (`None`: the first sight, silent),
/// and the new memory. A dead monster's telegraph is not heard. `special_cue_ticks`: the kind's
/// cue inside its special, that many ticks after the special's first tick seen here (`None`: no
/// cue). Pure; called once per tick.
pub fn monster_sounds(
    heard: Option<MonsterSoundMemory>,
    monster: &Monster,
    alive: bool,
    special_cue_ticks: Option<u32>,
) -> (Vec<MonsterSound>, MonsterSoundMemory) {
    let winding_up = alive && monster.mode == Mode::Windup;
    let in_special = alive && monster.mode == Mode::Special;
    let special_of = if in_special {
        monster.specials + 1
    } else {
        monster.specials
    };
    let special_ticks = match heard {
        Some(before) if in_special && before.special_of == special_of => before.special_ticks + 1,
        _ => 0,
    };
    let fighting = alive && is_fighting(monster.mode);
    let now = MonsterSoundMemory {
        alive,
        fighting,
        notices: heard.map_or(0, |before| before.notices),
        special_ticks,
        // The first sight is silent: a cue of a special seen mid-way counts as heard.
        special_cue_of: if heard.is_none() { special_of } else { 0 },
        specials: monster.specials,
        special_of: if in_special {
            monster.specials + 1
        } else {
            monster.specials
        },
        swings: monster.swings,
        hurts: monster.hurts,
        chitters: monster.chitters,
        windup_of: if winding_up {
            monster.swings + 1
        } else {
            monster.swings
        },
    };
    let Some(before) = heard else {
        return (Vec::new(), now);
    };
    let mut special_cue_of = before.special_cue_of;
    let mut sounds = Vec::new();
    let mut notices = before.notices;
    if fighting && !before.fighting {
        notices += 1;
        sounds.push(MonsterSound::Notice(notices));
    }
    if before.alive && !alive {
        sounds.push(MonsterSound::Death);
    }
    if winding_up && now.windup_of > before.windup_of {
        sounds.push(MonsterSound::BiteWindup(now.windup_of));
    }
    if now.swings > before.swings {
        sounds.push(MonsterSound::Bite(now.swings));
    }
    if now.hurts > before.hurts {
        sounds.push(MonsterSound::Hurt(now.hurts));
    }
    if now.chitters > before.chitters {
        sounds.push(MonsterSound::Chitter(now.chitters));
    }
    if in_special && now.special_of > before.special_of {
        sounds.push(MonsterSound::SpecialStart(now.special_of));
    }
    if now.specials > before.specials {
        sounds.push(MonsterSound::SpecialHit(now.specials));
    }
    if in_special
        && special_cue_ticks.is_some_and(|cue| special_ticks >= cue)
        && special_cue_of < special_of
    {
        sounds.push(MonsterSound::SpecialCue(special_of));
        special_cue_of = special_of;
    }
    // A rewound count is not heard again: keep the highest seen.
    let memory = MonsterSoundMemory {
        swings: now.swings.max(before.swings),
        hurts: now.hurts.max(before.hurts),
        chitters: now.chitters.max(before.chitters),
        windup_of: now.windup_of.max(before.windup_of),
        specials: now.specials.max(before.specials),
        special_of: now.special_of.max(before.special_of),
        special_ticks,
        special_cue_of,
        alive,
        fighting,
        notices,
    };
    (sounds, memory)
}

/// Whether a monster in `mode` counts towards its next idle chitter (idle at home or walking
/// home). Pure.
pub fn chitters_while(mode: Mode) -> bool {
    matches!(mode, Mode::Idle | Mode::Return)
}

/// A number from `name` and `count`, the same on every machine and platform (FNV-1a). Pure.
fn mix(name: &str, count: u32) -> u32 {
    let mut hash: u32 = 0x811c_9dc5;
    for byte in name.bytes().chain(count.to_le_bytes()) {
        hash ^= u32::from(byte);
        hash = hash.wrapping_mul(0x0100_0193);
    }
    hash
}

/// Ticks between the `chitters`-th chitter of the monster `name` and the next: 75% to 125% of
/// `every_ticks` (at least 1). Pure.
pub fn chitter_gap_ticks(every_ticks: u32, name: &str, chitters: u32) -> u32 {
    let spread = every_ticks / 2;
    let low = every_ticks - spread / 2;
    (low + mix(name, chitters) % (spread + 1)).max(1)
}

/// Which of `variants` idle cues the `chitters`-th chitter of `name` plays. Pure.
pub fn chitter_variant(variants: usize, name: &str, chitters: u32) -> usize {
    if variants == 0 {
        return 0;
    }
    (mix(name, chitters.wrapping_add(0x9e37)) as usize) % variants
}

/// On a monster whose kind chitters (authoritative machine only): ticks idle since its last chitter.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq)]
pub(crate) struct ChitterClock(pub u32);

/// Counts idle ticks and raises `Monster::chitters` when one is due (authoritative machine;
/// after `think`). A monster that notices, chases or attacks starts its count again.
pub(crate) fn count_chitters(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let config = world.resource::<MonstersConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let mut query = world.query_filtered::<(
        Entity,
        &Name,
        &Monster,
        &Health,
        Option<&ChitterClock>,
    ), (With<Brain>, Without<RetiredEntity>)>();
    let mut changes: Vec<(Entity, ChitterClock, Option<u32>)> = Vec::new();
    for (entity, name, monster, health, clock) in query.iter(world) {
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        if kind.sounds.idle.is_empty() || !health.is_alive() {
            continue;
        }
        let mut clock = clock.copied().unwrap_or_default();
        if !chitters_while(monster.mode) {
            clock.0 = 0;
            changes.push((entity, clock, None));
            continue;
        }
        clock.0 += 1;
        let every = ticks_from_seconds(kind.sounds.idle_every_seconds, timestep);
        if clock.0 >= chitter_gap_ticks(every, name.as_str(), monster.chitters) {
            clock.0 = 0;
            changes.push((entity, clock, Some(monster.chitters + 1)));
        } else {
            changes.push((entity, clock, None));
        }
    }
    for (entity, clock, chitters) in changes {
        let mut entity_mut = world.entity_mut(entity);
        entity_mut.insert(clock);
        if let Some(chitters) = chitters
            && let Some(mut monster) = entity_mut.get_mut::<Monster>()
        {
            monster.chitters = chitters;
        }
    }
}

/// Every monster this machine has, with where it stands and its health.
type HeardMonsters<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Name,
        &'static Monster,
        &'static Transform,
        Option<&'static Health>,
    ),
    Without<RetiredEntity>,
>;

/// Plays every monster's due sounds from where it stands (every machine; replays skipped: monsters
/// are never predicted).
pub(crate) fn play_monster_sounds(
    monsters: HeardMonsters,
    config: Res<MonstersConfig>,
    client: Res<NetLocalClient>,
    replaying: Res<NetReplaying>,
    time_fixed: Res<Time<Fixed>>,
    mut heard: Local<HashMap<Entity, MonsterSoundMemory>>,
    mut sounds: ResMut<SoundEvents>,
) {
    if replaying.0 {
        return;
    }
    let timestep = time_fixed.timestep();
    // Monsters are drawn in the server's past on a client.
    let time = if client.0.is_some() {
        EffectTime::RemoteView
    } else {
        EffectTime::Present
    };
    for (entity, name, monster, transform, health) in &monsters {
        let alive = health.is_none_or(Health::is_alive);
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        let cues = &kind.sounds;
        // The running (or last) special's own cues: each special of a kind sounds its own.
        let special_cues = cues.specials.get(monster.special as usize);
        let cue_ticks = special_cues.and_then(|special| {
            special
                .cue
                .as_ref()
                .map(|_| ticks_from_seconds(special.cue_seconds, timestep))
        });
        let (due, memory) = monster_sounds(heard.get(&entity).copied(), monster, alive, cue_ticks);
        heard.insert(entity, memory);
        for sound in due {
            let cue = match sound {
                MonsterSound::BiteWindup(_) => cues.bite_windup.as_ref(),
                MonsterSound::Bite(_) => cues.bite.as_ref(),
                MonsterSound::Hurt(_) => cues.hurt.as_ref(),
                MonsterSound::Notice(_) => cues.notice.as_ref(),
                MonsterSound::Death => cues.death.as_ref(),
                MonsterSound::SpecialStart(_) => special_cues.and_then(|it| it.start.as_ref()),
                MonsterSound::SpecialHit(_) => special_cues.and_then(|it| it.hit.as_ref()),
                MonsterSound::SpecialCue(_) => special_cues.and_then(|it| it.cue.as_ref()),
                MonsterSound::Chitter(count) => {
                    cues.idle
                        .get(chitter_variant(cues.idle.len(), name.as_str(), count))
                }
            };
            let Some(cue) = cue else {
                continue;
            };
            let id = format!("{}/{name}/{}", sound.what(), sound.count());
            let mut event = cue.event(id, Some(transform.translation), time);
            if matches!(sound, MonsterSound::Chitter(_)) {
                event.at = Some(SoundPosition {
                    position: transform.translation,
                    reach: cues.idle_reach,
                });
            }
            sounds.play(event);
        }
    }
    heard.retain(|entity, _| monsters.contains(*entity));
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rat(mode: Mode, swings: u32, hurts: u32, chitters: u32) -> Monster {
        Monster {
            kind: "rat".to_string(),
            spot: "a".to_string(),
            mode,
            swings,
            hurts,
            chitters,
            specials: 0,
            special: 0,
        }
    }

    #[test]
    fn the_first_sight_is_silent_even_mid_windup() {
        let (sounds, memory) = monster_sounds(None, &rat(Mode::Windup, 3, 2, 5), true, None);
        assert!(sounds.is_empty());
        assert_eq!(memory.windup_of, 4);
        let (again, _) = monster_sounds(Some(memory), &rat(Mode::Windup, 3, 2, 5), true, None);
        assert!(again.is_empty(), "the same wind-up is not heard late");
    }

    #[test]
    fn the_bite_is_a_telegraph_at_the_windup_and_a_snap_at_the_hit() {
        let (_, chasing) = monster_sounds(None, &rat(Mode::Chase, 0, 0, 0), true, None);
        let (start, winding) =
            monster_sounds(Some(chasing), &rat(Mode::Windup, 0, 0, 0), true, None);
        assert_eq!(start, vec![MonsterSound::BiteWindup(1)]);
        let (during, winding) =
            monster_sounds(Some(winding), &rat(Mode::Windup, 0, 0, 0), true, None);
        assert!(during.is_empty(), "once per wind-up");
        let (hit, recovering) =
            monster_sounds(Some(winding), &rat(Mode::Recover, 1, 0, 0), true, None);
        assert_eq!(hit, vec![MonsterSound::Bite(1)]);
        let (next, _) = monster_sounds(Some(recovering), &rat(Mode::Windup, 1, 0, 0), true, None);
        assert_eq!(next, vec![MonsterSound::BiteWindup(2)]);
    }

    #[test]
    fn hurts_and_chitters_are_heard_on_each_rise_never_on_a_rewind() {
        let (_, seen) = monster_sounds(None, &rat(Mode::Idle, 0, 0, 0), true, None);
        let (sounds, seen) = monster_sounds(Some(seen), &rat(Mode::Idle, 0, 1, 1), true, None);
        assert_eq!(
            sounds,
            vec![MonsterSound::Hurt(1), MonsterSound::Chitter(1)]
        );
        let (rewound, seen) = monster_sounds(Some(seen), &rat(Mode::Idle, 0, 0, 0), true, None);
        assert!(rewound.is_empty());
        let (again, _) = monster_sounds(Some(seen), &rat(Mode::Idle, 0, 1, 1), true, None);
        assert!(again.is_empty(), "a count already heard is not heard again");
    }

    #[test]
    fn the_alert_cry_plays_on_each_new_fight_and_the_death_cry_once() {
        let (_, seen) = monster_sounds(None, &rat(Mode::Idle, 0, 0, 0), true, None);
        let (sounds, seen) = monster_sounds(Some(seen), &rat(Mode::Chase, 0, 0, 0), true, None);
        assert_eq!(sounds, vec![MonsterSound::Notice(1)]);
        let (sounds, seen) = monster_sounds(Some(seen), &rat(Mode::Chase, 0, 0, 0), true, None);
        assert!(sounds.is_empty(), "once per fight");
        let (_, seen) = monster_sounds(Some(seen), &rat(Mode::Return, 0, 0, 0), true, None);
        let (sounds, seen) = monster_sounds(Some(seen), &rat(Mode::Chase, 0, 0, 0), true, None);
        assert_eq!(sounds, vec![MonsterSound::Notice(2)]);
        let (sounds, seen) = monster_sounds(Some(seen), &rat(Mode::Chase, 0, 0, 0), false, None);
        assert_eq!(sounds, vec![MonsterSound::Death]);
        let (sounds, _) = monster_sounds(Some(seen), &rat(Mode::Chase, 0, 0, 0), false, None);
        assert!(sounds.is_empty(), "once");
    }

    #[test]
    fn a_dead_monster_does_not_telegraph() {
        let (_, seen) = monster_sounds(None, &rat(Mode::Chase, 0, 0, 0), true, None);
        let (sounds, _) = monster_sounds(Some(seen), &rat(Mode::Windup, 0, 0, 0), false, None);
        assert_eq!(sounds, vec![MonsterSound::Death], "no telegraph");
    }

    #[test]
    fn the_special_cue_plays_its_ticks_after_the_start_once_and_never_on_a_late_first_sight() {
        let special = |specials| Monster {
            specials,
            ..rat(Mode::Special, 0, 0, 0)
        };
        let (_, mut memory) = monster_sounds(None, &rat(Mode::Chase, 0, 0, 0), true, Some(3));
        let mut heard = Vec::new();
        for _ in 0..6 {
            let (sounds, next) = monster_sounds(Some(memory), &special(0), true, Some(3));
            heard.push(sounds);
            memory = next;
        }
        assert_eq!(heard[0], vec![MonsterSound::SpecialStart(1)]);
        assert!(heard[1].is_empty() && heard[2].is_empty());
        assert_eq!(
            heard[3],
            vec![MonsterSound::SpecialCue(1)],
            "3 ticks after the start"
        );
        assert!(heard[4].is_empty() && heard[5].is_empty(), "once");
        // The next special counts again from its own start.
        let (landed, memory) = monster_sounds(
            Some(memory),
            &rat(Mode::SpecialRecover, 0, 0, 0),
            true,
            Some(3),
        );
        assert!(landed.is_empty());
        let mut memory = memory;
        let mut cues = 0;
        for tick in 0..5 {
            let (sounds, next) = monster_sounds(Some(memory), &special(1), true, Some(3));
            if sounds.contains(&MonsterSound::SpecialCue(2)) {
                assert_eq!(tick, 3);
                cues += 1;
            }
            memory = next;
        }
        assert_eq!(cues, 1);
        // A first sight mid-special stays silent for that special.
        let (_, mut late) = monster_sounds(None, &special(4), true, Some(3));
        for _ in 0..6 {
            let (sounds, next) = monster_sounds(Some(late), &special(4), true, Some(3));
            assert!(sounds.is_empty(), "{sounds:?}");
            late = next;
        }
    }

    #[test]
    fn chitters_only_while_idle_or_walking_home() {
        assert!(chitters_while(Mode::Idle));
        assert!(chitters_while(Mode::Return));
        for mode in [Mode::Notice, Mode::Chase, Mode::Windup, Mode::Recover] {
            assert!(!chitters_while(mode), "{mode:?}");
        }
    }

    #[test]
    fn chitter_gaps_spread_around_the_kinds_spacing_and_differ_between_rats() {
        let every = 400;
        let gaps: Vec<u32> = (0..50)
            .map(|count| chitter_gap_ticks(every, "monster_r1_1", count))
            .collect();
        assert!(gaps.iter().all(|gap| (300..=500).contains(gap)), "{gaps:?}");
        assert!(gaps.iter().any(|gap| *gap != gaps[0]), "they vary");
        assert_ne!(
            chitter_gap_ticks(every, "monster_r1_1", 0),
            chitter_gap_ticks(every, "monster_r2_1", 0),
            "two rats are not in step"
        );
        assert_eq!(chitter_gap_ticks(0, "x", 0), 1, "never every tick at 0");
        let variants: Vec<usize> = (0..20)
            .map(|count| chitter_variant(2, "monster_r1_1", count))
            .collect();
        assert!(
            variants.contains(&0) && variants.contains(&1),
            "{variants:?}"
        );
        assert_eq!(chitter_variant(0, "x", 3), 0);
    }
}
