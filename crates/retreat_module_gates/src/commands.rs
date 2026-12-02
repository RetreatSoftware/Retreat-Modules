//! `gates.*` and the assertions.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, RemoveNetEntity, RetiredEntity, UiHud,
};
use retreat_gameplay_api::{EntryGate, GateRank, is_authority};

use crate::life::{close_gate, open_gate, open_gates, spawn_one};
use crate::{GatesConfig, RANK_WIDGET};

fn need_authority(
    world: &World,
    args: &CommandArgs,
) -> Result<(), retreat_engine_api::CommandError> {
    if is_authority(world) {
        Ok(())
    } else {
        Err(args.failure("only the machine that decides the game opens and closes gates"))
    }
}

/// `gates.open <dungeon> <spot> [shown rank]`: opens a gate now (shown at its true rank unless
/// given).
pub(crate) fn open_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let count = args.rest(0).len();
    if !(2..=3).contains(&count) {
        return Err(args.failure("expected a dungeon, a spot and maybe a shown rank"));
    }
    need_authority(world, args)?;
    let dungeon: String = args.parse(0, "dungeon")?;
    let spot: String = args.parse(1, "spot")?;
    let config = world.resource::<GatesConfig>().clone();
    let Some(slot) = config.slot(&dungeon).cloned() else {
        let known: Vec<&str> = config
            .slots
            .iter()
            .map(|slot| slot.dungeon.0.as_str())
            .collect();
        return Err(args.failure(format!(
            "no gate slot `{dungeon}`; slots: {}",
            known.join(", ")
        )));
    };
    let Some(spot) = config.spot(&spot).cloned() else {
        let known: Vec<&str> = config.spots.iter().map(|spot| spot.name.as_str()).collect();
        return Err(args.failure(format!(
            "no gate spot `{spot}`; spots: {}",
            known.join(", ")
        )));
    };
    let shown = if count == 3 {
        let text: String = args.parse(2, "shown rank")?;
        GateRank::parse(&text)
            .ok_or_else(|| args.failure(format!("`{text}` is not a rank (E, D, C, B, A or S)")))?
    } else {
        slot.rank
    };
    open_gate(world, &slot, &spot, shown).map_err(|problem| args.failure(problem))?;
    Ok(CommandOutcome::Continue)
}

/// `gates.close <dungeon>`: closes the gate into that dungeon now, as if its time ran out.
pub(crate) fn close_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    need_authority(world, args)?;
    let dungeon: String = args.parse(0, "dungeon")?;
    let Some((gate, life)) = open_gates(world)
        .into_iter()
        .find(|(_, life)| life.dungeon.0 == dungeon)
    else {
        return Err(args.failure(format!("no gate into `{dungeon}` is open")));
    };
    close_gate(world, gate, &life.dungeon);
    Ok(CommandOutcome::Continue)
}

/// `gates.spawn_now`: one spawn check in this tick (the clock starts over).
pub(crate) fn spawn_now_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    need_authority(world, args)?;
    let config = world.resource::<GatesConfig>().clone();
    world.resource_mut::<crate::life::GateClock>().ticks = 0;
    spawn_one(world, &config);
    Ok(CommandOutcome::Continue)
}

/// The gates this machine sees: dungeon and gate.
fn seen_gates(world: &mut World) -> Vec<EntryGate> {
    let mut query =
        world.query_filtered::<&EntryGate, (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    query.iter(world).cloned().collect()
}

/// `assert.gates <count>`.
pub(crate) fn assert_count(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let found = seen_gates(world).len();
    if found == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!("{found} gates are seen, expected {expected}")))
    }
}

/// `assert.gate <dungeon> <open|cleared|closed>` (open: open and not cleared).
pub(crate) fn assert_gate(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let dungeon: String = args.parse(0, "dungeon")?;
    let expected: String = args.parse(1, "state")?;
    let gate = seen_gates(world)
        .into_iter()
        .find(|gate| gate.dungeon.0 == dungeon);
    let state = match gate {
        None => "closed",
        Some(gate) if gate.cleared => "cleared",
        Some(_) => "open",
    };
    if !["open", "cleared", "closed"].contains(&expected.as_str()) {
        return Err(args.failure(format!(
            "`{expected}` is not a gate state (open, cleared or closed)"
        )));
    }
    if state == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the gate into `{dungeon}` is {state}, expected {expected}"
        )))
    }
}

/// `assert.gate_rank_text <text...|none>`: this machine's rank text (`none`: nothing shown).
pub(crate) fn assert_rank_text(world: &mut World, args: &CommandArgs) -> CommandResult {
    if args.rest(0).is_empty() {
        return Err(args.failure("expected the text, or `none`"));
    }
    let expected = args.rest(0).join(" ");
    let expected = if expected == "none" {
        String::new()
    } else {
        expected
    };
    let shown = world
        .resource::<UiHud>()
        .widget(RANK_WIDGET)
        .filter(|state| state.visible)
        .map_or(String::new(), |state| state.text.clone());
    if shown == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the gate rank text is `{shown}`, expected `{expected}`"
        )))
    }
}
