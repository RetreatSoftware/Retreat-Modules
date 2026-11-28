//! One tick of the contract's projectiles (arrows and bolts). Runs on every machine (the shooter's
//! client predicts its own); hits are written only where the game is decided.

use bevy::prelude::*;
use retreat_engine_api::{
    EffectTime, NetLocalClient, NetPose, PhysicsShape, RemoveNetEntity, RetiredEntity, ShapeCast,
    VisualEffect, VisualEffects, cast_shape,
};
use retreat_gameplay_api::{HitRequested, Projectile, ProjectileSource};

use crate::who::{dead_combatants, may_harm, named};

/// An ended projectile stays this many ticks, so every client hears of its end.
pub const PROJECTILE_LINGER_TICKS: u32 = 16;

/// When this machine shows a projectile's events: the shooter's own at once, everyone else's when
/// the view of the server's past reaches them.
fn effect_time(client: NetLocalClient, projectile: &Projectile) -> EffectTime {
    match (client.0, projectile.player) {
        (Some(local), Some(owner)) if local == owner.0 => EffectTime::Present,
        (Some(_), _) => EffectTime::RemoteView,
        (None, _) => EffectTime::Present,
    }
}

/// Moves every projectile of `source` in name order; one that meets a body stops there, hurts it
/// if the shooter may (authoritative machine only), and is removed after
/// [`PROJECTILE_LINGER_TICKS`]. `hit_color` is the flash where it ends.
pub fn fly_projectiles(world: &mut World, source: ProjectileSource, hit_color: Color) {
    let mut query =
        world.query_filtered::<(Entity, &Name, &Projectile, &NetPose), Without<RetiredEntity>>();
    let mut flying: Vec<(String, Entity, Projectile, NetPose)> = query
        .iter(world)
        .filter(|(_, _, projectile, _)| projectile.source == source)
        .map(|(entity, name, projectile, pose)| {
            (name.to_string(), entity, projectile.clone(), *pose)
        })
        .collect();
    if flying.is_empty() {
        return;
    }
    flying.sort_by(|left, right| left.0.cmp(&right.0));
    let dt = world.resource::<Time<Fixed>>().timestep().as_secs_f32();
    let client = *world.resource::<NetLocalClient>();
    for (name, entity, mut projectile, mut pose) in flying {
        if projectile.ended > 0 {
            projectile.ended += 1;
            if projectile.ended > PROJECTILE_LINGER_TICKS {
                world.entity_mut(entity).insert(RemoveNetEntity);
            }
            world.entity_mut(entity).insert(projectile);
            continue;
        }
        let speed = projectile.velocity.length();
        let Some(direction) = projectile.velocity.try_normalize() else {
            projectile.ended = 1;
            world.entity_mut(entity).insert(projectile);
            continue;
        };
        let step = (speed * dt).min(projectile.range_left);
        let shooter = named(world, &projectile.shooter);
        let mut exclude = dead_combatants(world);
        exclude.extend(shooter);
        let start = pose.translation;
        let hit = cast_shape(
            world,
            &ShapeCast {
                shape: PhysicsShape::Ball {
                    radius: projectile.radius,
                },
                origin: start,
                rotation: Quat::IDENTITY,
                direction,
                max_distance: step,
                exclude,
            },
        );
        let travelled = hit.as_ref().map_or(step, |hit| hit.distance);
        pose.translation += direction * travelled;
        projectile.range_left -= travelled;
        if hit.is_some() || projectile.range_left <= 1.0e-3 {
            projectile.ended = 1;
            world.resource_mut::<VisualEffects>().play(VisualEffect {
                id: format!("{name}/end"),
                position: pose.translation,
                radius: projectile.radius * 3.0,
                color: hit_color,
                glow: 2.0,
                ticks: 10,
                time: effect_time(client, &projectile),
            });
            if client.0.is_none()
                && let Some(hit) = hit
                && may_harm(world, shooter, hit.entity)
            {
                world.write_message(HitRequested {
                    target: hit.entity,
                    attacker: shooter,
                    amount: projectile.damage,
                    kind: projectile.kind,
                    from: start,
                });
            }
        }
        world.entity_mut(entity).insert((projectile, pose));
    }
}
