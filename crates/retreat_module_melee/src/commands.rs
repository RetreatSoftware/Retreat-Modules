//! `melee.*` and its assertions. Clients may send `melee.swing` and `melee.guard`.

use bevy::prelude::*;
use retreat_combat_kit::{Swing, is_alive, is_hit_stunned, named, power_of, swing_hits};
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, NetLocalClient, RetiredEntity,
};
use retreat_gameplay_api::HitApplied;
use retreat_gameplay_api::{
    AttackSlow, AttackStarted, AttackTiming, GridItemCatalog, Guard, HitKind, LookAngles, MILLI,
    PendingHit, StopSprint, Vitals, WeaponProfile, actor, change_shown_actions, character_of,
    holds_shield, refused, scaled_damage, ticks_from_seconds, view_direction, wielded_weapon,
};

use crate::MeleeConfig;
use crate::combo::{ComboProgress, next_step, step_timing};
use crate::state::MeleeState;

/// What a body swings.
#[derive(Debug, Clone, PartialEq)]
pub(crate) struct MeleeWeapon {
    /// The name players read (`Bare hands` without a weapon).
    pub name: String,
    pub profile: WeaponProfile,
}

/// The melee weapon `body` swings: its main-hand melee weapon, bare hands when it holds none, or
/// `None` when it holds a bow or a staff (the `ranged` module's).
pub(crate) fn melee_weapon(world: &mut World, body: Entity) -> Option<MeleeWeapon> {
    match wielded_weapon(world, body) {
        Some((item, profile)) if profile.style.is_melee() => {
            let name = world
                .resource::<GridItemCatalog>()
                .base(&item.base)
                .map_or(item.base.clone(), |base| base.name.clone());
            Some(MeleeWeapon { name, profile })
        }
        Some(_) => None,
        None => Some(MeleeWeapon {
            name: "Bare hands".to_string(),
            profile: world.resource::<MeleeConfig>().fists,
        }),
    }
}

/// `melee.swing <yaw> <pitch> [view_tick]`.
pub(crate) fn swing_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let has_view = !args.rest(2).is_empty();
    args.expect_count(if has_view { 3 } else { 2 })?;
    let yaw: f32 = args.parse(0, "yaw")?;
    let pitch: f32 = args.parse(1, "pitch")?;
    let view_tick: f64 = if has_view {
        args.parse(2, "view_tick")?
    } else {
        0.0
    };
    if !(yaw.is_finite() && pitch.is_finite() && view_tick.is_finite()) {
        return Err(args.failure("the numbers must be finite"));
    }
    let player = actor(world, args)?;
    let Some(body) = character_of(world, player) else {
        return refused(world, args, "the player has no character");
    };
    if !is_alive(world, body) {
        return refused(world, args, "the dead do not swing");
    }
    if is_hit_stunned(world, body) {
        return refused(world, args, "reeling from a hit");
    }
    if world.get::<Guard>(body).is_some_and(|guard| guard.raised) {
        return refused(world, args, "lower the shield to swing");
    }
    let Some(weapon) = melee_weapon(world, body) else {
        return refused(world, args, "the main hand holds no melee weapon");
    };
    // `None`: bare hands (no weapon in the main hand).
    let shown_style = wielded_weapon(world, body).map(|(_, profile)| profile.style);
    let Some(mut state) = world.get::<MeleeState>(body).copied() else {
        return refused(world, args, "the character has no melee state yet");
    };
    let Some(step) = next_step(state.combo.as_ref()) else {
        return refused(world, args, "the weapon is not ready");
    };
    let config = world.resource::<MeleeConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    if let Some(vitals) = world.get::<Vitals>(body).copied() {
        let mut next = vitals;
        let rest = ticks_from_seconds(config.stamina_rest_seconds, timestep);
        if !next.try_spend_stamina(weapon.profile.cost * MILLI, rest) {
            return refused(world, args, "not enough stamina");
        }
        world.entity_mut(body).insert(next);
    }
    let steps = state
        .combo
        .map_or(config.combo_steps(shown_style), |running| running.steps);
    let timing = step_timing(
        &config.combo,
        steps,
        step,
        world.resource::<AttackTiming>().weapon_delay_ticks(
            shown_style,
            weapon.profile.attack_seconds,
            timestep,
        ),
        ticks_from_seconds(weapon.profile.attack_seconds, timestep).max(1),
        ticks_from_seconds(config.combo.window_seconds, timestep),
    );
    let delay = timing.windup;
    state.combo = Some(ComboProgress::starting(step, steps, &timing));
    state.swings += 1;
    state.last_direction = view_direction(LookAngles { yaw, pitch });
    state.last_arc_degrees = config.arc_of(weapon.profile.style);
    state.last_reach = weapon.profile.reach;
    state.pending = Some(PendingHit::starting_now(
        world, delay, yaw, pitch, view_tick,
    ));
    state.pending_damage = (weapon.profile.damage * timing.damage_percent).div_ceil(100);
    world.entity_mut(body).insert((
        state,
        // No moving until the step ends; a chained step replaces this with its own.
        AttackSlow {
            ticks_left: timing.ends_at,
            speed_percent: 0,
        },
        StopSprint,
    ));
    let seconds = |ticks: u32| ticks as f32 * timestep.as_secs_f32();
    change_shown_actions(world, body, |shown| {
        shown.count_combo_attack(
            shown_style,
            step,
            seconds(timing.windup),
            seconds(timing.ends_at - timing.windup),
        );
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    world.write_message(AttackStarted { attacker: body });
    // Without a hit time (the default game data) the swing lands at once, as it always did.
    if delay == 0 {
        land_swing(world, body);
    }
    Ok(CommandOutcome::Continue)
}

/// The pending swing of `body` lands now from where it stands, along the aim sent with the
/// command; where the game is decided, the hits (lag-compensated from the attacker's view moved on
/// by the delay).
pub(crate) fn land_swing(world: &mut World, body: Entity) {
    let Some(mut state) = world.get::<MeleeState>(body).copied() else {
        return;
    };
    let Some(hit) = state.pending.take() else {
        return;
    };
    let config = world.resource::<MeleeConfig>().clone();
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    state.last_origin = center;
    state.landed += 1;
    world.entity_mut(body).insert(state);
    // A client only predicts the swing: hits are the server's to judge.
    if world.resource::<NetLocalClient>().0.is_none() {
        let power = power_of(world, body, |stats| stats.melee_power);
        let swing = Swing {
            attacker: body,
            origin: center,
            forward: state.last_direction,
            arc_degrees: state.last_arc_degrees,
            reach: state.last_reach,
            radius: config.swing_radius,
            rays: (state.last_arc_degrees / 12.0).ceil() as u32 + 1,
            damage: scaled_damage(state.pending_damage, power),
            kind: HitKind::Melee,
        };
        swing_hits(world, &swing, hit.hit_view_tick());
    }
}

/// Each tick: pending swings count down and land at their hit time; one whose swinger died or
/// raised the guard meanwhile is cancelled (no hit, the stamina stays spent).
pub(crate) fn land_pending_swings(world: &mut World) {
    let mut bodies = world.query_filtered::<(Entity, &Name, &MeleeState), Without<RetiredEntity>>();
    let mut pending: Vec<(String, Entity)> = bodies
        .iter(world)
        .filter(|(_, _, state)| state.pending.is_some())
        .map(|(entity, name, _)| (name.to_string(), entity))
        .collect();
    pending.sort();
    for (_, body) in pending {
        let guarded = world.get::<Guard>(body).is_some_and(|guard| guard.raised);
        let mut state = *world.get::<MeleeState>(body).expect("queried");
        if !is_alive(world, body) || guarded {
            end_combo(world, body, &mut state);
            world.entity_mut(body).insert(state);
            continue;
        }
        let due = state.pending.as_mut().is_some_and(PendingHit::tick);
        world.entity_mut(body).insert(state);
        if due {
            land_swing(world, body);
        }
    }
}

/// `assert.melee_landed <entity> <count>`: swings whose hit time came.
pub(crate) fn assert_landed_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "count")?;
    let body = entity(world, args)?;
    let landed = world
        .get::<MeleeState>(body)
        .map_or(0, |state| state.landed);
    if landed != expected {
        return Err(args.failure(format!(
            "{landed} of its swings landed, expected {expected}"
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `melee.guard <0|1>`: raises the shield (with a shield in the off hand and stamina left) or
/// lowers it.
pub(crate) fn guard_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let raise: u8 = args.parse(0, "0 or 1")?;
    if raise > 1 {
        return Err(args.failure("give 0 (lower) or 1 (raise)"));
    }
    let player = actor(world, args)?;
    let Some(body) = character_of(world, player) else {
        return refused(world, args, "the player has no character");
    };
    let config = world.resource::<MeleeConfig>().clone();
    let raised = raise == 1;
    if raised {
        if !is_alive(world, body) {
            return refused(world, args, "the dead do not block");
        }
        if is_hit_stunned(world, body) {
            return refused(world, args, "reeling from a hit");
        }
        if !holds_shield(world, body) {
            return refused(world, args, "there is no shield in the off hand");
        }
        if world
            .get::<Vitals>(body)
            .is_some_and(|vitals| vitals.stamina_milli == 0)
        {
            return refused(world, args, "not enough stamina to block");
        }
    }
    if raised && let Some(mut state) = world.get::<MeleeState>(body).copied() {
        // Raising the guard cancels a swing still waiting for its hit time and ends the combo.
        end_combo(world, body, &mut state);
        world.entity_mut(body).insert(state);
    }
    world.entity_mut(body).insert(Guard {
        raised,
        arc_degrees: config.guard_arc_degrees,
        stamina_per_block: config.stamina_per_block,
    });
    Ok(CommandOutcome::Continue)
}

fn entity(world: &mut World, args: &CommandArgs) -> Result<Entity, CommandError> {
    let name: String = args.parse(0, "entity")?;
    named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))
}

/// `assert.melee_swings <entity> <count>`.
pub(crate) fn assert_swings_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: u32 = args.parse(1, "count")?;
    let body = entity(world, args)?;
    let swings = world
        .get::<MeleeState>(body)
        .map_or(0, |state| state.swings);
    if swings != expected {
        return Err(args.failure(format!("it swung {swings} times, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.guard <entity> <up|down>`.
pub(crate) fn assert_guard_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: String = args.parse(1, "up or down")?;
    let want_up = match expected.as_str() {
        "up" => true,
        "down" => false,
        _ => return Err(args.failure("give up or down")),
    };
    let body = entity(world, args)?;
    let up = world.get::<Guard>(body).is_some_and(|guard| guard.raised);
    if up != want_up {
        return Err(args.failure(format!("the guard is {}", if up { "up" } else { "down" })));
    }
    Ok(CommandOutcome::Continue)
}

/// A swing still waiting for its time is lost when its owner takes damage (the contract's attack
/// timing rules), and any damage ends the combo and frees the swinger to move (the hit reaction
/// replaces the attack's animation). Runs after the damage of the tick.
pub(crate) fn cancel_swings_of_the_hurt(
    mut hits: MessageReader<HitApplied>,
    mut states: Query<&mut MeleeState, Without<RetiredEntity>>,
    mut commands: Commands,
) {
    for hit in hits.read().filter(|hit| hit.amount > 0) {
        if let Ok(mut state) = states.get_mut(hit.target)
            && (state.pending.is_some() || state.combo.is_some())
        {
            state.pending = None;
            state.combo = None;
            commands.entity(hit.target).remove::<AttackSlow>();
        }
    }
}

/// Cancels the pending swing and ends the combo of `body`, freeing it to move. The caller writes
/// `state` back.
fn end_combo(world: &mut World, body: Entity, state: &mut MeleeState) {
    state.pending = None;
    if state.combo.take().is_some() {
        world.entity_mut(body).remove::<AttackSlow>();
    }
}

/// `assert.melee_step <entity> <step|none>`: the combo step running, counted from 1.
pub(crate) fn assert_step_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let expected: String = args.parse(1, "step or none")?;
    let want = match expected.as_str() {
        "none" => None,
        number => Some(
            number
                .parse::<u32>()
                .ok()
                .filter(|step| *step >= 1)
                .ok_or_else(|| args.failure("give a step from 1 or none"))?,
        ),
    };
    let body = entity(world, args)?;
    let running = world
        .get::<MeleeState>(body)
        .and_then(|state| state.combo)
        .map(|combo| combo.step + 1);
    if running != want {
        let shown = running.map_or("none".to_string(), |step| format!("step {step}"));
        return Err(args.failure(format!("the combo is at {shown}, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.melee_ready <entity>`: a swing would start now (not reeling from a hit, and no step
/// running or the running one's chain window is open and it is not the last). Scripts wait on it to chain at the chain point.
pub(crate) fn assert_ready_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let body = entity(world, args)?;
    if is_hit_stunned(world, body) {
        return Err(args.failure("the swinger reels from a hit (contract `HitStun`)"));
    }
    let combo = world.get::<MeleeState>(body).and_then(|state| state.combo);
    if next_step(combo.as_ref()).is_none() {
        let running = combo.expect("a missing combo is always ready");
        return Err(args.failure(format!(
            "the weapon is not ready: step {} of {} at tick {}, chain window {} to {}, ends at {}",
            running.step + 1,
            running.steps,
            running.elapsed,
            running.chain_at,
            running.window_end,
            running.ends_at
        )));
    }
    Ok(CommandOutcome::Continue)
}
