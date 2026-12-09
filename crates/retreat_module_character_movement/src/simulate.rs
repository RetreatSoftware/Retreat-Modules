//! Moving every character with the movement rule, spending stamina on sprints and dashes and
//! following forced motion (an ability's dash).

use crate::config::MovementConfig;
use crate::motion::{MovementStep, step_movement};
use crate::state::MovementState;
use bevy::prelude::*;
use retreat_engine_api::{CharacterGround, PhysicsVelocity, PhysicsVelocitySet, RetiredEntity};
use retreat_gameplay_api::{
    AttackSlow, ForcedMotion, Health, HitStun, LookAngles, MILLI, PlayerId, ShownActions,
    Sprinting, StopSprint, Vitals, horizontal_axes, is_stunned, ticks_from_seconds,
};

type Characters<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static PlayerId,
        &'static mut MovementState,
        &'static LookAngles,
        &'static PhysicsVelocity,
        Option<&'static CharacterGround>,
        Option<&'static Health>,
        Option<&'static mut Vitals>,
        Option<&'static mut ForcedMotion>,
        Option<&'static mut AttackSlow>,
        Option<&'static Sprinting>,
        Has<StopSprint>,
        Option<&'static ShownActions>,
        Option<&'static HitStun>,
    ),
    Without<RetiredEntity>,
>;

pub(crate) fn move_characters(
    mut characters: Characters,
    config: Res<MovementConfig>,
    time: Res<Time<Fixed>>,
    mut commands: Commands,
) {
    let rest = ticks_from_seconds(config.stamina_rest_seconds, time.timestep());
    let sprint_milli =
        (config.sprint_stamina_per_second * MILLI as f32 * time.timestep().as_secs_f32()).round()
            as u32;
    for (
        entity,
        _,
        mut state,
        look,
        velocity,
        ground,
        health,
        vitals,
        forced,
        slow,
        sprinting,
        stop,
        shown,
        stun,
    ) in &mut characters
    {
        // Reeling from a hit (contract `HitStun`): held still, a push in progress ends.
        let stunned = is_stunned(stun);
        if stop {
            // An attack or ability started: the sprint ends until the button is pressed again.
            state.sprint_cancelled = true;
            commands.entity(entity).remove::<StopSprint>();
        }
        let can_act = health.is_none_or(Health::is_alive);
        if let Some(mut forced) = forced
            && forced.ticks_left > 0
        {
            let push = *forced;
            forced.ticks_left = if stunned { 0 } else { forced.ticks_left - 1 };
            if can_act && !stunned {
                commands
                    .entity(entity)
                    .insert(PhysicsVelocitySet(push.velocity));
                continue;
            }
        }
        let speed_percent = match slow {
            Some(mut slow) if slow.ticks_left > 0 => {
                slow.ticks_left -= 1;
                slow.speed_percent
            }
            _ => 100,
        };
        let speed_percent = if stunned { 0 } else { speed_percent };
        let stamina = vitals.as_ref().map(|vitals| vitals.stamina_milli);
        let step = MovementStep {
            velocity: velocity.linear,
            grounded: ground.is_some_and(|ground| ground.grounded),
            yaw: look.yaw,
            can_act,
            can_sprint: stamina.is_none_or(|milli| milli > 0),
            can_dash: stamina.is_none_or(|milli| milli >= config.dash_stamina * MILLI),
            speed_percent,
            tick: time.timestep(),
        };
        let mut next = *state;
        let wanted = step_movement(&mut next, step, &config);
        let moving = next.input.advance != 0.0 || next.input.strafe != 0.0;
        let sprinting_now = Sprinting(
            can_act
                && moving
                && next.input.sprint
                && !next.sprint_cancelled
                && speed_percent >= 100
                && stamina.is_none_or(|milli| milli > 0)
                && next.dash_ticks_left == 0,
        );
        if sprinting != Some(&sprinting_now) {
            commands.entity(entity).insert(sprinting_now);
        }
        if let Some(mut vitals) = vitals {
            let mut pools = *vitals;
            if next.dashes > state.dashes {
                pools.try_spend_stamina(config.dash_stamina * MILLI, rest);
            }
            if sprinting_now.0 {
                pools.drain_stamina(sprint_milli, rest);
            }
            vitals.set_if_neq(pools);
        }
        if next.dashes > state.dashes {
            // Shown to every machine: the dodge and its direction relative to the look.
            let mut public = shown.copied().unwrap_or_default();
            public.dodges = public.dodges.wrapping_add(1);
            public.dodge_direction = dodge_relative_to_look(next.dash_direction, look.yaw);
            commands.entity(entity).insert(public);
        }
        state.set_if_neq(next);
        commands.entity(entity).insert(PhysicsVelocitySet(wanted));
    }
}

/// A dash direction on the ground (x, z) relative to a look `yaw`: x to the right, y forward.
pub(crate) fn dodge_relative_to_look(direction: Vec2, yaw: f32) -> Vec2 {
    let (forward, right) = horizontal_axes(yaw);
    let world = Vec3::new(direction.x, 0.0, direction.y);
    Vec2::new(world.dot(right), world.dot(forward)).normalize_or_zero()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_dodge_is_shown_relative_to_the_look() {
        // Looking along -Z (yaw 0): -Z is forward, +X is right.
        let forward = dodge_relative_to_look(Vec2::new(0.0, -1.0), 0.0);
        assert!(forward.distance(Vec2::new(0.0, 1.0)) < 1e-6, "{forward}");
        let right = dodge_relative_to_look(Vec2::new(1.0, 0.0), 0.0);
        assert!(right.distance(Vec2::new(1.0, 0.0)) < 1e-6, "{right}");
        // Turned a quarter left (yaw pi/2 looks along -X): a dash along -X is forward.
        let turned = dodge_relative_to_look(Vec2::new(-1.0, 0.0), std::f32::consts::FRAC_PI_2);
        assert!(turned.distance(Vec2::new(0.0, 1.0)) < 1e-5, "{turned}");
    }
}
