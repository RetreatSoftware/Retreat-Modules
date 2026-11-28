//! Moving every character with the movement rule, spending stamina on sprints and dashes and
//! following forced motion (an ability's dash).

use crate::config::MovementConfig;
use crate::motion::{MovementStep, step_movement};
use crate::state::MovementState;
use bevy::prelude::*;
use retreat_engine_api::{CharacterGround, PhysicsVelocity, PhysicsVelocitySet, RetiredEntity};
use retreat_gameplay_api::{
    AttackSlow, ForcedMotion, Health, LookAngles, MILLI, PlayerId, Sprinting, StopSprint, Vitals,
    ticks_from_seconds,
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
    ) in &mut characters
    {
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
            forced.ticks_left -= 1;
            if can_act {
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
        state.set_if_neq(next);
        commands.entity(entity).insert(PhysicsVelocitySet(wanted));
    }
}
