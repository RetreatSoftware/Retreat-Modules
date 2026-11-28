//! Loading, experience, stats and saving, where the game is decided.

use bevy::prelude::*;
use retreat_engine_api::serde_json::{Value, json};
use retreat_engine_api::{NetInputQueue, RecordKey, RecordStore, RemovePhysicsBody, RetiredEntity};
use retreat_gameplay_api::{
    ActiveBuffs, CharacterLevel, CharacterProgress, ClassCatalog, KnownAbilities, PlayerId,
    PlayingCharacter, Stats, XpAwarded, character_record_owner, derive_stats, equipped_items,
    gear_stats, is_authority, unlocked_abilities,
};

use crate::{PROGRESS_RECORD_PART, PROGRESS_RECORD_VERSION, ProgressionConfig, gain_xp};

fn record_key(character: &PlayingCharacter) -> RecordKey {
    RecordKey::new(character_record_owner(&character.id), PROGRESS_RECORD_PART)
}

/// The saved progress of a character (level 1 when there is none or it cannot be read).
fn saved_progress(world: &World, character: &PlayingCharacter) -> CharacterProgress {
    let fresh = CharacterProgress {
        level: 1,
        ..Default::default()
    };
    let Some(store) = world.get_resource::<RecordStore>() else {
        return fresh;
    };
    let key = record_key(character);
    let record = match store.read(&key) {
        Ok(Some(record)) => record,
        Ok(None) => return fresh,
        Err(error) => {
            error!("progression: {error}; {} starts at level 1", character.id.0);
            return fresh;
        }
    };
    if let Err(error) = record.check_not_newer_than(&key, PROGRESS_RECORD_VERSION) {
        error!("progression: {error}");
        return fresh;
    }
    let number = |field: &str| record.data.get(field).and_then(Value::as_u64).unwrap_or(0) as u32;
    CharacterProgress {
        level: number("level").max(1),
        xp: number("xp"),
        xp_to_next: 0,
        class: record
            .data
            .get("class")
            .and_then(Value::as_str)
            .map(str::to_string),
    }
}

/// Gives every playing body its saved progress (authoritative machine).
pub(crate) fn attach_progress(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let mut query = world.query_filtered::<(Entity, &PlayingCharacter), (
        With<PlayerId>,
        Without<CharacterProgress>,
        Without<RetiredEntity>,
        Without<RemovePhysicsBody>,
    )>();
    let new: Vec<(Entity, PlayingCharacter)> = query
        .iter(world)
        .map(|(body, playing)| (body, playing.clone()))
        .collect();
    let config = world.resource::<ProgressionConfig>().clone();
    for (body, playing) in new {
        let mut progress = saved_progress(world, &playing);
        // Brings `xp_to_next` up to date (and a level the curve already passed).
        gain_xp(&mut progress, 0, config.curve, config.max_level);
        world.entity_mut(body).insert(progress);
    }
}

/// Adds the tick's experience (authoritative machine).
pub(crate) fn award_xp(
    mut awards: MessageReader<XpAwarded>,
    mut bodies: Query<&mut CharacterProgress, Without<RetiredEntity>>,
    config: Res<ProgressionConfig>,
) {
    for award in awards.read() {
        let Ok(mut progress) = bodies.get_mut(award.body) else {
            continue;
        };
        let mut next = progress.clone();
        gain_xp(&mut next, award.amount, config.curve, config.max_level);
        progress.set_if_neq(next);
    }
}

/// Stats, level and known abilities of every body with progress (authoritative machine: only it
/// sees everyone's equipment).
pub(crate) fn derive_all(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let mut query = world.query_filtered::<(
        Entity,
        &CharacterProgress,
        &PlayingCharacter,
        Option<&ActiveBuffs>,
    ), Without<RetiredEntity>>();
    let bodies: Vec<(Entity, CharacterProgress, PlayingCharacter, Stats)> = query
        .iter(world)
        .map(|(body, progress, playing, buffs)| {
            (
                body,
                progress.clone(),
                playing.clone(),
                buffs.map_or(Stats::default(), ActiveBuffs::stats),
            )
        })
        .collect();
    let rules = world.resource::<ProgressionConfig>().stat_rules;
    let classes = world.resource::<ClassCatalog>().clone();
    for (body, progress, playing, buffs) in bodies {
        let gear = gear_stats(equipped_items(world, &playing.id).iter());
        let class = progress.class.as_deref().and_then(|id| classes.class(id));
        let class_gains = class.map_or(Stats::default(), |class| class.per_level);
        let stats = derive_stats(&rules, progress.level, class_gains, gear, buffs);
        let known = KnownAbilities(class.map_or(Vec::new(), |class| {
            unlocked_abilities(class, progress.level)
        }));
        let level = CharacterLevel(progress.level);
        let mut entity = world.entity_mut(body);
        if entity.get::<retreat_gameplay_api::CharacterStats>() != Some(&stats) {
            entity.insert(stats);
        }
        if entity.get::<KnownAbilities>() != Some(&known) {
            entity.insert(known);
        }
        if entity.get::<CharacterLevel>() != Some(&level) {
            entity.insert(level);
        }
    }
}

type ChangedProgress = (Changed<CharacterProgress>, Without<RetiredEntity>);

/// Saves the progress of every body whose progress changed (authoritative machine with records).
pub(crate) fn save_changed(
    changed: Query<(&CharacterProgress, &PlayingCharacter), ChangedProgress>,
    queue: Res<NetInputQueue>,
    store: Option<ResMut<RecordStore>>,
) {
    // A client has no records; `accepting` is the contract's "this machine does not decide".
    let (false, Some(mut store)) = (queue.accepting, store) else {
        return;
    };
    for (progress, playing) in &changed {
        let data = json!({
            "level": progress.level,
            "xp": progress.xp,
            "class": progress.class,
        });
        if let Err(error) = store.put(record_key(playing), PROGRESS_RECORD_VERSION, data) {
            error!(
                "progression: the progress of {} cannot be saved: {error}",
                playing.id.0
            );
        }
    }
}
