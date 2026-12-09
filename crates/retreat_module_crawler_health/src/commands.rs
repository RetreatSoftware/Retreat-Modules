//! `crawler_health.*` and its assertions.

use bevy::prelude::*;
use retreat_combat_kit::named;
use retreat_engine_api::{CommandArgs, CommandOutcome, CommandResult, Intangible};
use retreat_gameplay_api::{
    Health, HitKind, HitRequested, HitStun, actor, is_stunned, playing_body, refused, route_request,
};

/// `crawler_health.hurt <entity> <amount>`: a hit from the world (no attacker), judged like any.
pub(crate) fn hurt_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let name: String = args.parse(0, "entity")?;
    let amount: u32 = args.parse(1, "amount")?;
    let target =
        named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))?;
    let from = world
        .get::<Transform>(target)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    world.write_message(HitRequested {
        target,
        attacker: None,
        amount,
        kind: HitKind::Melee,
        from,
    });
    Ok(CommandOutcome::Continue)
}

/// `crawler_health.test_heal`: a player request; the character is alive at full health again.
pub(crate) fn test_heal_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "crawler_health.test_heal".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    let Some(mut health) = world.get::<Health>(body).copied() else {
        return refused(world, args, "the character has no hit points yet");
    };
    let max = health.max();
    health = Health::full(max);
    world
        .entity_mut(body)
        .insert((health, crate::HealthRecovery::default()))
        .remove::<Intangible>();
    Ok(CommandOutcome::Continue)
}

fn health_of(
    world: &mut World,
    args: &CommandArgs,
) -> Result<Health, retreat_engine_api::CommandError> {
    let name: String = args.parse(0, "entity")?;
    let entity =
        named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))?;
    world
        .get::<Health>(entity)
        .copied()
        .ok_or_else(|| args.failure(format!("`{name}` has no hit points")))
}

/// `assert.crawler_health <entity> <points>`.
pub(crate) fn assert_health_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "points")?;
    let health = health_of(world, args)?;
    if health.current() != expected {
        return Err(args.failure(format!(
            "it has {} of {} hit points, expected {expected}",
            health.current(),
            health.max()
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.crawler_health_below <entity> <points>` (crawler phase 6): fewer hit points than that.
/// For a network script that waits for damage it cannot time exactly: recovery moves the exact
/// value on before a loaded client may see it.
pub(crate) fn assert_health_below_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let limit: u32 = args.parse(1, "points")?;
    let health = health_of(world, args)?;
    if health.current() >= limit {
        return Err(args.failure(format!(
            "it has {} of {} hit points, expected fewer than {limit}",
            health.current(),
            health.max()
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.crawler_dead <entity>`.
pub(crate) fn assert_dead_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let health = health_of(world, args)?;
    if health.is_alive() {
        return Err(args.failure(format!("it is alive with {} hit points", health.current())));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.hit_stun <entity> <on|off>` (the hit reaction rule, 2026-12-09): whether the entity
/// reels from a hit now (the contract's `HitStun`), so a script waits for the reaction to end
/// before it acts, as a player must (`wait_until 30 assert.hit_stun <entity> off`).
pub(crate) fn assert_hit_stun_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let name: String = args.parse(0, "entity")?;
    let expected = match args.parse::<String>(1, "on|off")?.as_str() {
        "on" => true,
        "off" => false,
        other => {
            return Err(args.failure(format!("`{other}` is not `on` or `off`")));
        }
    };
    let target =
        named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))?;
    let stun = world.get::<HitStun>(target);
    if is_stunned(stun) != expected {
        let left = stun.map_or(0, |stun| stun.ticks_left);
        return Err(args.failure(format!(
            "expected the hit stun {}, it has {left} ticks left",
            if expected { "on" } else { "off" }
        )));
    }
    Ok(CommandOutcome::Continue)
}
