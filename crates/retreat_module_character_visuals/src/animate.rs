//! Steps every layered character's [`Animator`] once a frame (render only, on each machine).

use crate::config::CharacterVisualsConfig;
use crate::layered::{Animator, AnimatorInput};
use bevy::prelude::*;
use retreat_engine_api::{CharacterGround, PhysicsVelocity, RetiredEntity};
use retreat_gameplay_api::{Guard, Health, LookAngles, PlayerId, ShownActions};

type Characters<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        Option<&'static PhysicsVelocity>,
        Option<&'static CharacterGround>,
        Option<&'static LookAngles>,
        Option<&'static Health>,
        Option<&'static ShownActions>,
        Option<&'static Guard>,
        Option<&'static mut Animator>,
    ),
    (With<PlayerId>, With<Name>, Without<RetiredEntity>),
>;

/// Frame time: the virtual clock, so under a command script every frame is one fixed tick and the
/// pictures are the same on every run.
pub(crate) fn animate_layered_characters(
    mut characters: Characters,
    config: Res<CharacterVisualsConfig>,
    time: Res<Time>,
    mut commands: Commands,
) {
    let Some(layered) = &config.layered else {
        return;
    };
    let dt = time.delta_secs();
    for (entity, velocity, ground, look, health, shown, guard, animator) in &mut characters {
        let input = AnimatorInput {
            velocity: velocity.map_or(Vec3::ZERO, |velocity| velocity.linear),
            facing: look.map_or(0.0, |look| look.yaw),
            grounded: ground.is_none_or(|ground| ground.grounded),
            health: health.map(Health::current),
            shown: shown.copied().unwrap_or_default(),
            guard_raised: guard.is_some_and(|guard| guard.raised),
        };
        match animator {
            Some(mut animator) => animator.step(&layered.animations, &input, dt),
            None => {
                let mut animator = Animator::default();
                animator.step(&layered.animations, &input, 0.0);
                commands.entity(entity).insert(animator);
            }
        }
    }
}
