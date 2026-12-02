//! `monsters.*` (scripts and tests) and the assertions.

use bevy::prelude::*;
use retreat_combat_kit::named;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, RemovePhysicsBody, RetiredEntity,
};
use retreat_gameplay_api::{Health, HitKind, HitRequested};

use crate::Monster;
use crate::life::SpotLives;

/// The living monster of `spot`, if any.
fn monster_of(world: &mut World, spot: &str) -> Option<Entity> {
    let name = world.resource::<SpotLives>().0.get(spot)?.alive.clone()?;
    named(world, &name)
}

fn spot_monster(world: &mut World, args: &CommandArgs) -> Result<Option<Entity>, CommandError> {
    let spot: String = args.parse(0, "spot")?;
    if !world.resource::<SpotLives>().0.contains_key(&spot) {
        let known: Vec<String> = world.resource::<SpotLives>().0.keys().cloned().collect();
        return Err(args.failure(format!(
            "there is no monster spot `{spot}` (or none appeared yet); spots: {}",
            known.join(", ")
        )));
    }
    Ok(monster_of(world, &spot))
}

/// `monsters.kill_all`: every living monster takes a deadly hit from the world.
pub(crate) fn kill_all_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let spots: Vec<String> = world.resource::<SpotLives>().0.keys().cloned().collect();
    for spot in spots {
        if let Some(monster) = monster_of(world, &spot) {
            let amount = world.get::<Health>(monster).map_or(0, Health::max);
            world.write_message(HitRequested {
                target: monster,
                attacker: None,
                amount,
                kind: HitKind::Melee,
                from: Vec3::ZERO,
            });
        }
    }
    Ok(CommandOutcome::Continue)
}

/// `monsters.respawn_now`: every waiting spot's monster appears in the next tick, except a defeated
/// boss, which waits for its dungeon's reset (`DungeonReset`) as in play.
pub(crate) fn respawn_now_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    for life in world.resource_mut::<SpotLives>().0.values_mut() {
        life.respawn_ticks = 0;
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monsters <alive>`.
pub(crate) fn assert_count_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "alive")?;
    let alive = world
        .resource::<SpotLives>()
        .0
        .values()
        .filter(|life| life.alive.is_some())
        .count();
    if alive != expected {
        return Err(args.failure(format!("{alive} monsters are alive, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_alive <spot>`.
pub(crate) fn assert_alive_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    if spot_monster(world, args)?.is_none() {
        return Err(args.failure("its monster is dead (waiting to come back)"));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_dead <spot>`.
pub(crate) fn assert_dead_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    if spot_monster(world, args)?.is_some() {
        return Err(args.failure("its monster is alive"));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_mode <spot> <mode>`.
pub(crate) fn assert_mode_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: String = args.parse(1, "mode")?;
    let monster = spot_monster(world, args)?.ok_or_else(|| args.failure("its monster is dead"))?;
    let mode = world
        .get::<Monster>(monster)
        .map_or("none", |monster| monster.mode.word());
    if mode != expected {
        return Err(args.failure(format!("it is in mode {mode}, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monsters_seen <count>`: how many living monsters this machine has (a client has only
/// those in its interest: its character's area, near enough).
pub(crate) fn assert_seen_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let seen = world
        .query_filtered::<&Monster, (Without<RetiredEntity>, Without<RemovePhysicsBody>)>()
        .iter(world)
        .count();
    if seen != expected {
        return Err(args.failure(format!(
            "this machine has {seen} monsters, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}
