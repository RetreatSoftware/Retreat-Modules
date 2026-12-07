//! `monsters.*` (scripts and tests) and the assertions.

use bevy::prelude::*;
use retreat_combat_kit::named;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, RemovePhysicsBody, RetiredEntity,
};
use retreat_gameplay_api::{Health, HitKind, HitRequested};

use crate::Monster;
use crate::animate::{MonsterAnimator, MonsterLayer};
use crate::brain::Brain;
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
    // A dead monster's body stays for its death clip; it is not counted.
    let seen = world
        .query_filtered::<(&Monster, Option<&Health>), (Without<RetiredEntity>, Without<RemovePhysicsBody>)>()
        .iter(world)
        .filter(|(_, health)| health.is_none_or(|health| health.is_alive()))
        .count();
    if seen != expected {
        return Err(args.failure(format!(
            "this machine has {seen} monsters, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// The monsters this machine draws at `spot` (`all`: every one), living or dying, not retired.
fn shown_at(world: &mut World, spot: &str) -> Vec<Entity> {
    world
        .query_filtered::<(Entity, &Monster), (Without<RetiredEntity>, Without<RemovePhysicsBody>)>(
        )
        .iter(world)
        .filter(|(_, monster)| spot == "all" || monster.spot == spot)
        .map(|(entity, _)| entity)
        .collect()
}

fn shown_or_fail(world: &mut World, args: &CommandArgs) -> Result<Vec<Entity>, CommandError> {
    let spot: String = args.parse(0, "spot")?;
    let found = shown_at(world, &spot);
    if found.is_empty() {
        return Err(args.failure(format!(
            "this machine draws no monster at spot `{spot}` (wait for it to appear or for its \
             model's first frame)"
        )));
    }
    Ok(found)
}

/// `monsters.freeze <spot|all> <on|off>`: the animation clock of those monsters on this machine
/// stops (the pose holds for a picture) or runs again. Looks only.
pub(crate) fn freeze_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let on = match args.parse::<String>(1, "on|off")?.as_str() {
        "on" => true,
        "off" => false,
        other => return Err(args.failure(format!("expected on or off, got `{other}`"))),
    };
    for entity in shown_or_fail(world, args)? {
        let mut animator = world.get::<MonsterAnimator>(entity).cloned().ok_or_else(|| {
            args.failure("that monster has no animated model (a plain capsule or a tinted fox without clips)")
        })?;
        animator.frozen = on;
        world.entity_mut(entity).insert(animator);
    }
    Ok(CommandOutcome::Continue)
}

/// `monsters.pose <spot|all> <clip|off> [seconds]`: one clip alone on the whole body at a fixed
/// time (a close-up of any clip), or back to the rules. Looks only.
pub(crate) fn pose_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let clip: String = args.parse(1, "clip")?;
    let seconds: f32 = if !args.rest(2).is_empty() {
        args.parse(2, "seconds")?
    } else {
        0.0
    };
    if !(seconds.is_finite() && seconds >= 0.0) {
        return Err(args.failure(format!("seconds must be 0 or more, got {seconds}")));
    }
    for entity in shown_or_fail(world, args)? {
        let Some(mut animator) = world.get::<MonsterAnimator>(entity).cloned() else {
            return Err(args.failure("that monster has no animated model"));
        };
        animator.posed = (clip != "off").then(|| (clip.clone(), seconds));
        world.entity_mut(entity).insert(animator);
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_clip <spot> <base|head> <clip|nothing>`: on this machine, the strongest clip of
/// that layer of the spot's monster (`nothing`: the layer plays nothing).
pub(crate) fn assert_clip_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let layer_word: String = args.parse(1, "layer")?;
    let layer = MonsterLayer::from_word(&layer_word)
        .ok_or_else(|| args.failure(format!("layer is base or head, got `{layer_word}`")))?;
    let expected: String = args.parse(2, "clip")?;
    let entity = shown_or_fail(world, args)?[0];
    let animator = world
        .get::<MonsterAnimator>(entity)
        .ok_or_else(|| args.failure("that monster has no animated model"))?;
    let playing = animator
        .playing(layer)
        .into_iter()
        .max_by(|a, b| a.weight.total_cmp(&b.weight))
        .map(|entry| format!("{} at {:.3} s", entry.clip, entry.time));
    let actual = playing.clone().unwrap_or_else(|| "nothing".to_string());
    let matches = match &playing {
        None => expected == "nothing",
        Some(text) => text.split(' ').next() == Some(expected.as_str()),
    };
    if !matches {
        return Err(args.failure(format!(
            "its {} layer plays {actual}, expected {expected}",
            layer.word()
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_bite <spot> <ticks>` (where the game is decided): the spot's living monster's
/// last wind-up hurt someone exactly `<ticks>` ticks after it began, and nothing it did hurt
/// anyone earlier in that wind-up (the hit lands at its clip's hit time, not one tick before).
pub(crate) fn assert_bite_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "ticks")?;
    let monster = spot_monster(world, args)?.ok_or_else(|| args.failure("its monster is dead"))?;
    let brain = world
        .get::<Brain>(monster)
        .ok_or_else(|| args.failure("only the machine that decides the game knows its bites"))?;
    match brain.bite_hits.first() {
        None => Err(args.failure(format!(
            "its last wind-up (began {} ticks ago) has hurt nobody yet",
            brain.windup_age
        ))),
        Some(first) if *first != expected => Err(args.failure(format!(
            "its bite hurt at tick {first} of the wind-up, expected {expected} (all hits: {:?})",
            brain.bite_hits
        ))),
        Some(_) => Ok(CommandOutcome::Continue),
    }
}

/// `assert.monster_release <spot> <ticks>`: a ranged monster's glob left its socket exactly
/// `ticks` after its wind-up began (the attack clip's hit time), not one tick before. Where the
/// game is decided.
pub(crate) fn assert_release_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "ticks")?;
    let monster = spot_monster(world, args)?.ok_or_else(|| args.failure("its monster is dead"))?;
    let brain = world
        .get::<Brain>(monster)
        .ok_or_else(|| args.failure("only the machine that decides the game knows its releases"))?;
    match brain.releases.first() {
        None => Err(args.failure(format!(
            "its last wind-up (began {} ticks ago) has thrown nothing yet",
            brain.windup_age
        ))),
        Some(first) if *first != expected => Err(args.failure(format!(
            "its glob left at tick {first} of the wind-up, expected {expected} (all: {:?})",
            brain.releases
        ))),
        Some(_) => Ok(CommandOutcome::Continue),
    }
}

/// `assert.monster_projectiles <spot> <count>`: how many globs of that spot's monster this machine
/// has in the air or just ended (a client proves it received them).
pub(crate) fn assert_projectiles_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let spot: String = args.parse(0, "spot")?;
    let expected: usize = args.parse(1, "count")?;
    let flying = world
        .query_filtered::<&retreat_gameplay_api::Projectile, Without<RetiredEntity>>()
        .iter(world)
        .filter(|projectile| {
            projectile.source == retreat_gameplay_api::ProjectileSource::Monster
                && projectile.shooter.starts_with(&format!("monster_{spot}_"))
        })
        .count();
    if flying != expected {
        return Err(args.failure(format!(
            "this machine has {flying} globs of `{spot}`, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_body <spot> <shown|gone>`: whether this machine still draws a body of the spot
/// (living, or dead while its death clip plays).
pub(crate) fn assert_body_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let spot: String = args.parse(0, "spot")?;
    let expected: String = args.parse(1, "shown|gone")?;
    let shown = !shown_at(world, &spot).is_empty();
    match (expected.as_str(), shown) {
        ("shown", true) | ("gone", false) => Ok(CommandOutcome::Continue),
        ("shown", false) => Err(args.failure("this machine draws no body of that spot")),
        ("gone", true) => Err(args.failure("this machine still draws a body of that spot")),
        (other, _) => Err(args.failure(format!("expected shown or gone, got `{other}`"))),
    }
}

/// `assert.monster_telegraph <spot> <shown|gone>`: whether this machine draws the ground telegraph
/// of the spot's monster (an area kind winding up).
pub(crate) fn assert_telegraph_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: String = args.parse(1, "shown|gone")?;
    let monsters = shown_at(world, &args.parse::<String>(0, "spot")?);
    let shown = world
        .query::<&crate::burst::MonsterTelegraphOf>()
        .iter(world)
        .any(|of| monsters.contains(&of.0));
    match (expected.as_str(), shown) {
        ("shown", true) | ("gone", false) => Ok(CommandOutcome::Continue),
        ("shown", false) => Err(args.failure("this machine draws no telegraph of that spot")),
        ("gone", true) => Err(args.failure("this machine still draws a telegraph of that spot")),
        (other, _) => Err(args.failure(format!("expected shown or gone, got `{other}`"))),
    }
}

/// `assert.monster_fragments <spot> <count>`: how many burst fragments of the spot's monster this
/// machine has flying.
pub(crate) fn assert_fragments_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: usize = args.parse(1, "count")?;
    let monsters = shown_at(world, &args.parse::<String>(0, "spot")?);
    let flying = world
        .query::<&crate::burst::BurstFragment>()
        .iter(world)
        .filter(|fragment| monsters.contains(&fragment.monster))
        .count();
    if flying != expected {
        return Err(args.failure(format!(
            "this machine has {flying} fragments of that spot's monster, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_glow <spot> <material> <min> <max>`: the emissive multiple this machine gives
/// that material of the spot's monster (1: its own glow, 0: dark) is within min and max.
pub(crate) fn assert_glow_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(4)?;
    let material: String = args.parse(1, "material")?;
    let min: f32 = args.parse(2, "min")?;
    let max: f32 = args.parse(3, "max")?;
    let entity = shown_or_fail(world, args)?[0];
    let glow = world
        .get::<retreat_engine_api::MaterialGlow>(entity)
        .ok_or_else(|| {
            args.failure(
                "that monster has no material glow yet (no glow data, or no animated model)",
            )
        })?;
    let factor = glow
        .factor_of(&material)
        .ok_or_else(|| args.failure(format!("its glow does not drive material `{material}`")))?;
    if !(min..=max).contains(&factor) {
        return Err(args.failure(format!(
            "material `{material}` glows at {factor:.3}, expected {min} to {max}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

fn shown_or_gone(args: &CommandArgs, shown: bool, what: &str) -> CommandResult {
    let expected: String = args.parse(1, "shown|gone")?;
    match (expected.as_str(), shown) {
        ("shown", true) | ("gone", false) => Ok(CommandOutcome::Continue),
        ("shown", false) => Err(args.failure(format!("this machine draws no {what} of that spot"))),
        ("gone", true) => {
            Err(args.failure(format!("this machine still draws a {what} of that spot")))
        }
        (other, _) => Err(args.failure(format!("expected shown or gone, got `{other}`"))),
    }
}

/// `assert.monster_mark <spot> <shown|gone>`: whether this machine draws the marked-spot telegraph
/// of the spot's monster's special (its start to its hit).
pub(crate) fn assert_mark_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let monsters = shown_at(world, &args.parse::<String>(0, "spot")?);
    let shown = world
        .query::<&crate::special::MonsterMarkOf>()
        .iter(world)
        .any(|of| monsters.contains(&of.0));
    shown_or_gone(args, shown, "special mark")
}

/// How many telegraph parts with marker `M` of the spot's monster this machine draws.
fn count_mark_parts<M: Component>(world: &mut World, spot: &str) -> usize {
    let monsters = shown_at(world, spot);
    world
        .query_filtered::<&crate::special::MonsterMarkOf, With<M>>()
        .iter(world)
        .filter(|of| monsters.contains(&of.0))
        .count()
}

/// `assert.monster_marks <spot> <count>`: how many marked spots (circles) of the spot's monster's
/// special this machine draws.
pub(crate) fn assert_marks_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: usize = args.parse(1, "count")?;
    let spot: String = args.parse(0, "spot")?;
    let drawn = count_mark_parts::<crate::special::MonsterMarkCircle>(world, &spot);
    if drawn != expected {
        return Err(args.failure(format!(
            "this machine draws {drawn} marked spots of that spot's monster, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_rocks <spot> <count>`: how many boulders of the spot's monster's special this
/// machine draws now (falling before the hit, lying on the spots for `rest_seconds` after it).
pub(crate) fn assert_rocks_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: usize = args.parse(1, "count")?;
    let spot: String = args.parse(0, "spot")?;
    let drawn = count_mark_parts::<crate::special::MonsterRock>(world, &spot);
    if drawn != expected {
        return Err(args.failure(format!(
            "this machine draws {drawn} falling rocks of that spot's monster, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_dust <spot> <count>`: how many impact dust bursts of the spot's monster's
/// special this machine draws now (one per spot, from the hit for the rockfall's `dust_seconds`).
pub(crate) fn assert_dust_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: usize = args.parse(1, "count")?;
    let spot: String = args.parse(0, "spot")?;
    let drawn = count_mark_parts::<crate::special::MonsterDust>(world, &spot);
    if drawn != expected {
        return Err(args.failure(format!(
            "this machine draws {drawn} impact dust bursts of that spot's monster, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_intangible <spot> <yes|no>`: whether the spot's monster cannot be hit on this
/// machine now (a special hiding it; the engine's shared `Intangible`).
pub(crate) fn assert_intangible_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: String = args.parse(1, "yes|no")?;
    let entity = shown_or_fail(world, args)?[0];
    let intangible = world
        .get::<retreat_engine_api::Intangible>(entity)
        .is_some();
    match (expected.as_str(), intangible) {
        ("yes", true) | ("no", false) => Ok(CommandOutcome::Continue),
        ("yes", false) => Err(args.failure("it can be hit (not intangible)")),
        ("no", true) => Err(args.failure("it cannot be hit (intangible)")),
        (other, _) => Err(args.failure(format!("expected yes or no, got `{other}`"))),
    }
}

/// `assert.monster_relocated <spot> <ticks>` (where the game is decided): the spot's monster's last
/// special moved it to its mark exactly `ticks` after the special began, and its feet stand within
/// 0.5 m of the mark (on the ground plane) now.
pub(crate) fn assert_relocated_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "ticks")?;
    let monster = spot_monster(world, args)?.ok_or_else(|| args.failure("its monster is dead"))?;
    let brain = world
        .get::<Brain>(monster)
        .ok_or_else(|| args.failure("only the machine that decides the game knows its moves"))?;
    let Some((age, mark)) = brain.relocated else {
        return Err(args.failure(format!(
            "its last special (began {} ticks ago) has not moved it",
            brain.windup_age
        )));
    };
    if age != expected {
        return Err(args.failure(format!(
            "it moved at tick {age} of its special, expected {expected}"
        )));
    }
    let at = world
        .get::<Transform>(monster)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let off = at.xz().distance(mark.xz());
    if off > 0.5 {
        return Err(args.failure(format!(
            "it stands {off:.2} m from its mark {mark} (at {at})"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_releases <spot> <ticks...>` (where the game is decided): every tick, counted
/// from the start of its wind-up or special, at which its last attack dealt damage or threw, in
/// order. A special whose spots hit one after another (`stagger_seconds`) lists each spot's tick;
/// a shockwave lists the ticks it reached someone.
pub(crate) fn assert_releases_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let count = args.rest(0).len();
    if count < 2 {
        return Err(args.failure("expected <spot> <ticks...> (at least one tick)"));
    }
    let expected = (1..count)
        .map(|index| args.parse::<u32>(index, "ticks"))
        .collect::<Result<Vec<u32>, _>>()?;
    let monster = spot_monster(world, args)?.ok_or_else(|| args.failure("its monster is dead"))?;
    let brain = world
        .get::<Brain>(monster)
        .ok_or_else(|| args.failure("only the machine that decides the game knows its releases"))?;
    if brain.releases != expected {
        return Err(args.failure(format!(
            "its last attack released at ticks {:?}, expected {expected:?} (began {} ticks ago)",
            brain.releases, brain.windup_age
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_crystals <spot> <count>`: how many erupting crystals of the spot's monster's
/// special this machine draws now (rising at each spot's hit, standing `rest_seconds` after it).
pub(crate) fn assert_crystals_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: usize = args.parse(1, "count")?;
    let spot: String = args.parse(0, "spot")?;
    let drawn = count_mark_parts::<crate::special::MonsterCrystal>(world, &spot);
    if drawn != expected {
        return Err(args.failure(format!(
            "this machine draws {drawn} erupting crystals of that spot's monster, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.monster_shockwave <spot> <shown|gone>`: whether this machine draws the expanding
/// shockwave ring of the spot's monster's special now.
pub(crate) fn assert_shockwave_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let spot: String = args.parse(0, "spot")?;
    let shown = count_mark_parts::<crate::special::MonsterShockwaveRing>(world, &spot) > 0;
    shown_or_gone(args, shown, "shockwave ring")
}

/// `assert.monster_special <spot> <index>`: which of its kind's specials the spot's monster runs or
/// ran last (the shared `Monster::special`, so a client proves it too).
pub(crate) fn assert_special_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "index")?;
    let entity = shown_or_fail(world, args)?[0];
    let monster = world
        .get::<Monster>(entity)
        .ok_or_else(|| args.failure("the spot's entity is not a monster"))?;
    if monster.special != expected {
        return Err(args.failure(format!(
            "its special is number {} (from 0), expected {expected}",
            monster.special
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `monsters.special_cooldown <spot> <index> <seconds>` (where the game is decided): sets how long
/// until special `index` of the spot's monster may start again, as if it had just been used. The
/// real cooldown rule, so a check can choose which special comes next.
pub(crate) fn special_cooldown_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let index: usize = args.parse(1, "index")?;
    let seconds: f32 = args.parse(2, "seconds")?;
    if !(seconds.is_finite() && seconds >= 0.0) {
        return Err(args.failure(format!("seconds must be 0 or more, got {seconds}")));
    }
    let monster = spot_monster(world, args)?.ok_or_else(|| args.failure("its monster is dead"))?;
    let kind_id = world
        .get::<Monster>(monster)
        .map(|monster| monster.kind.clone())
        .ok_or_else(|| args.failure("the spot's entity is not a monster"))?;
    let specials = world
        .resource::<crate::MonstersConfig>()
        .kind(&kind_id)
        .map_or(0, |kind| kind.specials.len());
    if index >= specials {
        return Err(args.failure(format!(
            "kind `{kind_id}` has {specials} specials (numbered from 0), not number {index}"
        )));
    }
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let mut brain = world
        .get_mut::<Brain>(monster)
        .ok_or_else(|| args.failure("only the machine that decides the game has its brain"))?;
    if brain.special_cooldowns.len() < specials {
        brain.special_cooldowns.resize(specials, 0);
    }
    brain.special_cooldowns[index] = retreat_gameplay_api::ticks_from_seconds(seconds, timestep);
    Ok(CommandOutcome::Continue)
}
