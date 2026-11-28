//! `progression.*` and its assertions.

use bevy::prelude::*;
use retreat_combat_kit::named;
use retreat_engine_api::{CommandArgs, CommandError, CommandOutcome, CommandResult};
use retreat_gameplay_api::{
    CharacterProgress, CharacterStats, ClassCatalog, KnownAbilities, Stats, XpAwarded, XpSource,
    actor, playing_body, refused, route_request, show_item_notice,
};

/// `progression.choose_class <class>`: a player request; allowed once, from the choosing level.
pub(crate) fn choose_class_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let class: String = args.parse(0, "class")?;
    if !route_request(world, format!("progression.choose_class {class}")) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    let catalog = world.resource::<ClassCatalog>().clone();
    let Some(chosen) = catalog.class(&class) else {
        let known: Vec<&str> = catalog.classes.iter().map(|c| c.id.as_str()).collect();
        return refused(
            world,
            args,
            &format!("there is no class `{class}`; classes: {}", known.join(", ")),
        );
    };
    let Some(mut progress) = world.get::<CharacterProgress>(body).cloned() else {
        return refused(world, args, "the character's progress is not loaded yet");
    };
    if progress.class.is_some() {
        return refused(world, args, "the character already has a class");
    }
    if progress.level < catalog.choose_at_level {
        let why = format!(
            "a class is chosen at level {}; the character is level {}",
            catalog.choose_at_level, progress.level
        );
        show_item_notice(world, body, why.clone());
        return refused(world, args, &why);
    }
    progress.class = Some(chosen.id.clone());
    world.entity_mut(body).insert(progress);
    Ok(CommandOutcome::Continue)
}

/// `progression.test_xp <amount>`: a player request; experience from a test button.
pub(crate) fn test_xp_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let amount: u32 = args.parse(0, "amount")?;
    if !route_request(world, format!("progression.test_xp {amount}")) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    world.write_message(XpAwarded {
        body,
        amount,
        source: XpSource::Test,
    });
    Ok(CommandOutcome::Continue)
}

fn entity(world: &mut World, args: &CommandArgs) -> Result<Entity, CommandError> {
    let name: String = args.parse(0, "entity")?;
    named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))
}

fn progress(world: &mut World, args: &CommandArgs) -> Result<CharacterProgress, CommandError> {
    let body = entity(world, args)?;
    world
        .get::<CharacterProgress>(body)
        .cloned()
        .ok_or_else(|| args.failure("it has no progress (not a playing character yet)"))
}

/// `assert.progress <entity> <level> <xp>`.
pub(crate) fn assert_progress_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let level: u32 = args.parse(1, "level")?;
    let xp: u32 = args.parse(2, "xp")?;
    let progress = progress(world, args)?;
    if (progress.level, progress.xp) != (level, xp) {
        return Err(args.failure(format!(
            "it is level {} with {} of {} experience, expected level {level} with {xp}",
            progress.level, progress.xp, progress.xp_to_next
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.class <entity> <class|none>`.
pub(crate) fn assert_class_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: String = args.parse(1, "class")?;
    let progress = progress(world, args)?;
    let actual = progress.class.unwrap_or_else(|| "none".to_string());
    if actual != expected {
        return Err(args.failure(format!("its class is {actual}, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.stats <entity> <str> <agi> <int> <vit>`: the totals.
pub(crate) fn assert_stats_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(5)?;
    let expected = Stats::new(
        args.parse(1, "str")?,
        args.parse(2, "agi")?,
        args.parse(3, "int")?,
        args.parse(4, "vit")?,
    );
    let body = entity(world, args)?;
    let actual = world
        .get::<CharacterStats>(body)
        .map(|stats| stats.stats)
        .ok_or_else(|| args.failure("it has no stats yet"))?;
    if actual != expected {
        return Err(args.failure(format!(
            "its stats are {}, expected {}",
            actual.describe(),
            expected.describe()
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.knows <entity> <ability>`.
pub(crate) fn assert_knows_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let ability: String = args.parse(1, "ability")?;
    let body = entity(world, args)?;
    let known = world
        .get::<KnownAbilities>(body)
        .cloned()
        .unwrap_or_default();
    if !known.0.contains(&ability) {
        return Err(args.failure(format!(
            "it does not know `{ability}`; it knows: {}",
            if known.0.is_empty() {
                "nothing".to_string()
            } else {
                known.0.join(", ")
            }
        )));
    }
    Ok(CommandOutcome::Continue)
}
