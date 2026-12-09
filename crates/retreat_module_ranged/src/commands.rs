//! `ranged.shoot`, its input and assertions.

use bevy::prelude::*;
use retreat_combat_kit::{
    PressMemory, aim_from_view, is_alive, is_hit_stunned, local_body, named, power_of,
};
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, CursorCapture, InputActions, NetInputQueue,
    NetPose, NetReplaying, RetiredEntity, spawn_predicted,
};
use retreat_gameplay_api::HitApplied;
use retreat_gameplay_api::{
    AttackSlow, AttackTiming, GridItemCatalog, HitKind, LookAngles, MILLI, PendingHit, PlayerId,
    Projectile, ProjectileLook, ProjectileSource, StopSprint, Vitals, WeaponProfile, WeaponStyle,
    actor, as_hit_input, character_of, issue, refused, scaled_damage, ticks_from_seconds,
    view_direction, wielded_weapon,
};

use crate::{RangedConfig, RangedState};

/// How far above the body's middle a shot leaves (about the chest).
const SHOT_HEIGHT: f32 = 0.3;

/// The bow or staff in `body`'s main hand: its name and profile.
pub(crate) fn ranged_weapon(world: &mut World, body: Entity) -> Option<(String, WeaponProfile)> {
    let (item, profile) = wielded_weapon(world, body)?;
    if profile.style.is_melee() {
        return None;
    }
    let name = world
        .resource::<GridItemCatalog>()
        .base(&item.base)
        .map_or(item.base.clone(), |base| base.name.clone());
    Some((name, profile))
}

/// Whether `vitals` has what one shot of `profile` costs (stamina for a bow, mana for a staff).
fn can_pay(vitals: Option<&Vitals>, profile: &WeaponProfile) -> bool {
    vitals.is_none_or(|vitals| match profile.style {
        WeaponStyle::Staff => vitals.mana_milli >= profile.cost * MILLI,
        _ => vitals.stamina_milli >= profile.cost * MILLI,
    })
}

/// `ranged.shoot <yaw> <pitch>`.
pub(crate) fn shoot_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let yaw: f32 = args.parse(0, "yaw")?;
    let pitch: f32 = args.parse(1, "pitch")?;
    if !(yaw.is_finite() && pitch.is_finite()) {
        return Err(args.failure("the numbers must be finite"));
    }
    let player = actor(world, args)?;
    let Some(body) = character_of(world, player) else {
        return refused(world, args, "the player has no character");
    };
    if !is_alive(world, body) {
        return refused(world, args, "the dead do not shoot");
    }
    if is_hit_stunned(world, body) {
        return refused(world, args, "reeling from a hit");
    }
    let Some((_, profile)) = ranged_weapon(world, body) else {
        return refused(world, args, "the main hand holds no bow or staff");
    };
    let Some(mut state) = world.get::<RangedState>(body).copied() else {
        return refused(world, args, "the character has no ranged state yet");
    };
    if state.cooldown_ticks > 0 {
        return refused(world, args, "the weapon is not ready");
    }
    let config = world.resource::<RangedConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    if let Some(vitals) = world.get::<Vitals>(body).copied() {
        if !can_pay(Some(&vitals), &profile) {
            return refused(world, args, "not enough stamina or mana");
        }
        let mut next = vitals;
        match profile.style {
            WeaponStyle::Staff => next.try_spend_mana(profile.cost * MILLI),
            _ => next.try_spend_stamina(
                profile.cost * MILLI,
                ticks_from_seconds(config.stamina_rest_seconds, timestep),
            ),
        };
        world.entity_mut(body).insert(next);
    }
    state.cooldown_ticks = ticks_from_seconds(profile.attack_seconds, timestep).max(1);
    let delay = world.resource::<AttackTiming>().weapon_delay_ticks(
        Some(profile.style),
        profile.attack_seconds,
        timestep,
    );
    state.pending = Some(PendingHit::starting_now(world, delay, yaw, pitch, 0.0));
    state.pending_staff = profile.style == WeaponStyle::Staff;
    state.pending_damage = profile.damage;
    state.pending_reach = profile.reach;
    world.entity_mut(body).insert((
        state,
        AttackSlow {
            ticks_left: ticks_from_seconds(config.draw_slow_seconds, timestep),
            speed_percent: config.draw_slow_percent,
        },
        StopSprint,
    ));
    retreat_gameplay_api::change_shown_actions(world, body, |shown| {
        shown.count_attack(Some(profile.style), profile.attack_seconds);
    });
    // Ends an arrival protection at once (entry portals, crawler phase 4).
    world.write_message(retreat_gameplay_api::AttackStarted { attacker: body });
    // Without a release time (the default game data) the shot leaves at once, as it always did.
    if delay == 0 {
        release_shot(world, body);
    }
    Ok(CommandOutcome::Continue)
}

/// The pending shot of `body` leaves now: an arrow or bolt from where the shooter stands along the
/// aim it sent, made with `spawn_predicted` under the command's input moved on by the delay (the
/// same name on the shooter's client and the server); the shot counts (and is heard) now.
pub(crate) fn release_shot(world: &mut World, body: Entity) {
    let Some(mut state) = world.get::<RangedState>(body).copied() else {
        return;
    };
    let Some(hit) = state.pending.take() else {
        return;
    };
    let staff = state.pending_staff;
    state.shots += 1;
    if staff {
        state.bolts += 1;
    }
    world.entity_mut(body).insert(state);
    let config = world.resource::<RangedConfig>().clone();
    let power = if staff {
        power_of(world, body, |stats| stats.spell_power)
    } else {
        power_of(world, body, |stats| stats.ranged_power)
    };
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let shooter = world
        .get::<Name>(body)
        .map_or(String::new(), |name| name.to_string());
    let player = world.get::<PlayerId>(body).copied();
    let direction = view_direction(LookAngles {
        yaw: hit.yaw,
        pitch: hit.pitch,
    });
    let (look, speed, radius, kind) = if staff {
        (
            ProjectileLook::Bolt,
            config.bolt_speed,
            config.bolt_radius,
            HitKind::Spell,
        )
    } else {
        (
            ProjectileLook::Arrow,
            config.arrow_speed,
            config.arrow_radius,
            HitKind::Ranged,
        )
    };
    let projectile = Projectile {
        source: ProjectileSource::Ranged,
        look,
        shooter,
        player,
        velocity: direction * speed,
        radius,
        damage: scaled_damage(state.pending_damage, power),
        kind,
        range_left: state.pending_reach,
        ended: 0,
    };
    as_hit_input(world, &hit, |world| {
        spawn_predicted(
            world,
            if staff { "bolt" } else { "arrow" },
            (projectile, NetPose::at(center + Vec3::Y * SHOT_HEIGHT)),
        );
    });
}

/// Each tick: pending shots count down and leave at their release time; one whose shooter died
/// meanwhile is cancelled (nothing leaves, the cost stays spent).
pub(crate) fn release_pending_shots(world: &mut World) {
    let mut bodies =
        world.query_filtered::<(Entity, &Name, &RangedState), Without<RetiredEntity>>();
    let mut pending: Vec<(String, Entity)> = bodies
        .iter(world)
        .filter(|(_, _, state)| state.pending.is_some())
        .map(|(entity, name, _)| (name.to_string(), entity))
        .collect();
    pending.sort();
    for (_, body) in pending {
        let mut state = *world.get::<RangedState>(body).expect("queried");
        if !is_alive(world, body) {
            state.pending = None;
            world.entity_mut(body).insert(state);
            continue;
        }
        let due = state.pending.as_mut().is_some_and(PendingHit::tick);
        world.entity_mut(body).insert(state);
        if due {
            release_shot(world, body);
        }
    }
}

/// This machine's attack button with a bow or staff, turned into `ranged.shoot`.
pub(crate) fn send_input(world: &mut World, mut memory: Local<PressMemory>) {
    if world.resource::<NetReplaying>().0 {
        return;
    }
    let cursor_wanted = world
        .get_resource::<CursorCapture>()
        .is_some_and(|cursor| cursor.wanted);
    let down = world.resource::<InputActions>().is_held("ranged_attack");
    let (held, _) = memory.update(down, cursor_wanted);
    if !held {
        return;
    }
    let Some(body) =
        local_body(world).filter(|body| is_alive(world, *body) && !is_hit_stunned(world, *body))
    else {
        return;
    };
    let Some((_, profile)) = ranged_weapon(world, body) else {
        return;
    };
    let Some(state) = world.get::<RangedState>(body).copied() else {
        return;
    };
    let ticks_until_run = u32::from(world.resource::<NetInputQueue>().accepting);
    if state.cooldown_ticks > ticks_until_run || !can_pay(world.get::<Vitals>(body), &profile) {
        return;
    }
    let from = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| transform.translation)
        + Vec3::Y * SHOT_HEIGHT;
    let Some(aim) = aim_from_view(world, body, from, profile.reach, 0.0) else {
        return;
    };
    issue(world, format!("ranged.shoot {} {}", aim.yaw, aim.pitch));
}

/// `assert.ranged_shots <entity> <count>`.
pub(crate) fn assert_shots_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let name: String = args.parse(0, "entity")?;
    let expected: u32 = args.parse(1, "count")?;
    let body =
        named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))?;
    let shots = world
        .get::<RangedState>(body)
        .map_or(0, |state| state.shots);
    if shots != expected {
        return Err(args.failure(format!("it shot {shots} times, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.projectiles <count>`: this module's projectiles still flying.
pub(crate) fn assert_projectiles_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let flying = world
        .query_filtered::<&Projectile, Without<RetiredEntity>>()
        .iter(world)
        .filter(|projectile| projectile.source == ProjectileSource::Ranged && projectile.ended == 0)
        .count();
    if flying != expected {
        return Err(args.failure(format!("{flying} are flying, expected {expected}")));
    }
    Ok(CommandOutcome::Continue)
}

/// A shot still waiting for its time is lost when its owner takes damage (the contract's attack
/// timing rules). Runs after the damage of the tick.
pub(crate) fn cancel_shots_of_the_hurt(
    mut hits: MessageReader<HitApplied>,
    mut states: Query<&mut RangedState, Without<RetiredEntity>>,
) {
    for hit in hits.read().filter(|hit| hit.amount > 0) {
        if let Ok(mut state) = states.get_mut(hit.target)
            && state.pending.is_some()
        {
            state.pending = None;
        }
    }
}
