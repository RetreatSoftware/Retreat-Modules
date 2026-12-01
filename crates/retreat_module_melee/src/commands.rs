//! `melee.*` and its assertions. Clients may send `melee.swing` and `melee.guard`.

use bevy::prelude::*;
use retreat_combat_kit::{Swing, is_alive, named, power_of, swing_hits};
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, EffectTime, NetLocalClient,
};
use retreat_gameplay_api::{
    AttackSlow, AttackStarted, GridItemCatalog, Guard, HitKind, LookAngles, MILLI, StopSprint,
    Vitals, WeaponProfile, actor, change_shown_actions, character_of, holds_shield, refused,
    scaled_damage, ticks_from_seconds, view_direction, wielded_weapon,
};

use crate::MeleeConfig;
use crate::looks::play_swing;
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
    if state.cooldown_ticks > 0 {
        return refused(world, args, "the weapon is not ready");
    }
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
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let direction = view_direction(LookAngles { yaw, pitch });
    let arc = config.arc_of(weapon.profile.style);
    state.cooldown_ticks = ticks_from_seconds(weapon.profile.attack_seconds, timestep).max(1);
    state.swings += 1;
    state.last_origin = center;
    state.last_direction = direction;
    state.last_arc_degrees = arc;
    state.last_reach = weapon.profile.reach;
    world.entity_mut(body).insert((
        state,
        AttackSlow {
            ticks_left: ticks_from_seconds(config.swing_slow_seconds, timestep),
            speed_percent: config.swing_slow_percent,
        },
        StopSprint,
    ));
    change_shown_actions(world, body, |shown| {
        shown.count_attack(shown_style, weapon.profile.attack_seconds);
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    world.write_message(AttackStarted { attacker: body });
    let name = world
        .get::<Name>(body)
        .map_or(String::new(), |name| name.to_string());
    play_swing(world, &name, &state, EffectTime::Present);
    // A client only predicts the swing: hits are the server's to judge.
    if world.resource::<NetLocalClient>().0.is_none() {
        let power = power_of(world, body, |stats| stats.melee_power);
        let swing = Swing {
            attacker: body,
            origin: center,
            forward: direction,
            arc_degrees: arc,
            reach: weapon.profile.reach,
            radius: config.swing_radius,
            rays: (arc / 12.0).ceil() as u32 + 1,
            damage: scaled_damage(weapon.profile.damage, power),
            kind: HitKind::Melee,
        };
        swing_hits(world, &swing, view_tick);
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
