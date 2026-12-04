//! Blood: a spray of small falling drops wherever something with hit points loses some.
//!
//! Render only (not synced, not hashed, hits nothing). It watches the contract's synced `Health`
//! instead of `HitApplied`, which only the authoritative machine has: so every machine shows it,
//! for players and monsters alike. A blocked hit takes nothing and so bleeds nothing; a changed
//! maximum is not a hit; the first sight of an entity is silent. Replayed ticks are skipped.
//! The drops are this module's own entities because the engine's `VisualEffects` cannot move.
//!
//! Command: `assert.blood_sprays <count>` (sprays shown on this machine so far).

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, CommandArgs, CommandOutcome, CommandResult, NetReplaying, RetiredEntity,
    SphereVisual,
};
use retreat_gameplay_api::{GameplaySystems, Health, add_gameplay_contract};

const DROPS_PER_SPRAY: u32 = 24;
const DROP_LIFE_TICKS: u32 = 28;
const GRAVITY: f32 = 9.0;
const BLOOD_COLOR: Color = Color::srgb(0.6, 0.0, 0.0);
/// A little light of its own, so it reads in the dark mines.
const BLOOD_GLOW: f32 = 0.5;

/// Sprays shown on this machine so far.
#[derive(Resource, Default, Debug)]
pub struct BloodLog {
    pub sprays: u64,
}

/// One flying drop.
#[derive(Component, Debug)]
pub struct BloodDrop {
    velocity: Vec3,
    ticks_left: u32,
}

/// Adds blood.
pub struct BloodModulePlugin;

impl Plugin for BloodModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<BloodLog>()
            .init_resource::<NetReplaying>()
            .register_command(
                "assert.blood_sprays",
                "assert.blood_sprays <count>",
                assert_sprays_command,
            )
            .add_systems(
                FixedUpdate,
                (move_drops, spray_on_lost_health)
                    .chain()
                    .after(GameplaySystems::Damage)
                    .before(GameplaySystems::Drops),
            );
    }
}

/// Where drop `index` starts (from the body's middle) and how fast it leaves: a fixed pattern
/// around the body, so runs are reproducible.
fn drop_launch(index: u32) -> (Vec3, Vec3) {
    // The golden angle spreads any number of drops evenly around.
    let angle = index as f32 * 2.399_963;
    let out = Vec3::new(
        bevy::math::ops::cos(angle),
        0.0,
        bevy::math::ops::sin(angle),
    );
    let speed = 0.4 + (index % 3) as f32 * 0.35;
    let up = 0.4 + (index % 4) as f32 * 0.4;
    (
        out * 0.32 + Vec3::Y * (0.05 + (index % 5) as f32 * 0.06),
        out * speed + Vec3::Y * up,
    )
}

fn spray_on_lost_health(
    replaying: Res<NetReplaying>,
    bodies: Query<(Entity, &Health, &Transform), Without<RetiredEntity>>,
    mut seen: Local<BTreeMap<Entity, Health>>,
    mut log: ResMut<BloodLog>,
    mut commands: Commands,
) {
    if replaying.0 {
        return;
    }
    let mut now = BTreeMap::new();
    for (entity, health, transform) in &bodies {
        now.insert(entity, *health);
        let hurt = seen.get(&entity).is_some_and(|before| {
            before.max() == health.max() && health.current() < before.current()
        });
        if !hurt {
            continue;
        }
        log.sprays += 1;
        for index in 0..DROPS_PER_SPRAY {
            let (offset, velocity) = drop_launch(index);
            commands.spawn((
                // The engine draws only named entities; the spray count keeps names unique.
                Name::new(format!("blood/{}/{index}", log.sprays)),
                Transform::from_translation(transform.translation + offset),
                SphereVisual {
                    radius: 0.016 + (index % 3) as f32 * 0.009,
                    color: BLOOD_COLOR,
                    glow: BLOOD_GLOW,
                },
                BloodDrop {
                    velocity,
                    ticks_left: DROP_LIFE_TICKS,
                },
            ));
        }
    }
    *seen = now;
}

fn move_drops(
    replaying: Res<NetReplaying>,
    time: Res<Time<Fixed>>,
    mut drops: Query<(Entity, &mut BloodDrop, &mut Transform)>,
    mut commands: Commands,
) {
    if replaying.0 {
        return;
    }
    let seconds = time.timestep().as_secs_f32();
    for (entity, mut drop, mut transform) in &mut drops {
        drop.ticks_left -= 1;
        if drop.ticks_left == 0 {
            commands.entity(entity).despawn();
            continue;
        }
        drop.velocity.y -= GRAVITY * seconds;
        transform.translation += drop.velocity * seconds;
    }
}

fn assert_sprays_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: u64 = args.parse(0, "count")?;
    let sprays = world.resource::<BloodLog>().sprays;
    if sprays == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{sprays} blood sprays were shown, expected {expected}"
        )))
    }
}
