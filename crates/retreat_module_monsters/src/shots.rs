//! A ranged monster's projectile (the cave spider's Venom Spit, 2026-12-04): where it leaves, how
//! it flies and how it looks.
//!
//! Rules (`docs/modules/monsters.md` lists them in words):
//! - It leaves in the **server tick the wind-up ends** (the attack clip's hit time), from the
//!   muzzle its clip's release frame puts its socket at ([`crate::MonsterProjectile`]: forward,
//!   side and height in the monster's own frame), along the aim the monster committed when the
//!   wind-up began (it does not turn meanwhile, `brain::decide`).
//! - A headless server runs no animation, so the muzzle cannot be read off the model: it is
//!   measured once from the rig and the clip and carried in the clips' contract
//!   (`hit_socket_release` in `<monster>_animations.json`), which is the game's data.
//! - It is the contract's [`Projectile`] with [`ProjectileSource::Monster`], flown by the combat
//!   kit's shared flight, so it meets walls, rock and bodies exactly as an arrow does: the first
//!   body it touches stops it and takes its damage (a raised guard in front blocks it,
//!   `crawler_health`), and a wall simply ends it.
//! - It is shared state on a named entity, so every client that receives the monster's area sees
//!   the glob fly; nothing is predicted (monsters are server-driven).

use bevy::prelude::*;
use retreat_combat_kit::fly_projectiles;
use retreat_engine_api::{
    HideVisuals, NetLocalClient, NetPose, RemoteInterpolation, RenderSmoothing, SphereVisual,
};
use retreat_gameplay_api::{
    HitKind, Projectile, ProjectileLook, ProjectileSource, horizontal_axes,
};

use crate::{Monster, MonsterKind, MonsterProjectile, MonstersConfig};

/// Where a projectile leaves and where it goes, from the monster's place and the aim it committed.
/// Pure (`feet` is the monster's feet, `yaw` the aim it holds through the wind-up).
pub fn muzzle(shot: &MonsterProjectile, feet: Vec3, yaw: f32) -> (Vec3, Vec3) {
    // `horizontal_axes` gives the front and the right; the monster's own frame measures its left
    // (the rig's x, `rig.md`).
    let (forward, right) = horizontal_axes(yaw);
    let left = -right;
    let from = feet
        + forward * shot.muzzle_forward
        + left * shot.muzzle_side
        + Vec3::Y * shot.muzzle_height;
    // The launch direction: the front turned by the socket's own yaw (toward its left) and pitch.
    let turn = Quat::from_axis_angle(Vec3::Y, shot.launch_yaw_degrees.to_radians());
    let flat = turn * forward;
    let pitch = shot.launch_pitch_degrees.to_radians();
    let direction = (flat * ops_cos(pitch) + Vec3::Y * ops_sin(pitch))
        .try_normalize()
        .unwrap_or(forward);
    (from, direction)
}

fn ops_cos(radians: f32) -> f32 {
    bevy::math::ops::cos(radians)
}

fn ops_sin(radians: f32) -> f32 {
    bevy::math::ops::sin(radians)
}

/// The name of the projectile a monster's `shots`-th attack throws (the same on every machine).
pub fn projectile_name(monster: &str, shots: u32) -> String {
    format!("spit_{monster}_{shots}")
}

/// The glob of `kind`'s `shots`-th attack leaves now (authoritative machine; called from `think`
/// in the tick the wind-up ends).
pub(crate) fn release_projectile(
    world: &mut World,
    monster: &str,
    entity: Entity,
    center: Vec3,
    yaw: f32,
    kind: &MonsterKind,
    shots: u32,
) {
    let Some(ranged) = kind.ranged.as_ref() else {
        return;
    };
    let shot = &ranged.projectile;
    let size = kind.body(*world.resource::<retreat_gameplay_api::CharacterSize>());
    let (from, direction) = muzzle(shot, size.feet(center), yaw);
    let damage = crate::scaled(
        kind.attack.damage,
        world
            .get::<crate::life::Strength>(entity)
            .map_or(1.0, |strength| strength.0),
    );
    let projectile = Projectile {
        source: ProjectileSource::Monster,
        look: ProjectileLook::Spit,
        shooter: monster.to_string(),
        player: None,
        velocity: direction * shot.speed,
        radius: shot.radius,
        damage,
        kind: HitKind::Ranged,
        range_left: shot.flight,
        ended: 0,
    };
    world.spawn((
        Name::new(projectile_name(monster, shots)),
        projectile,
        NetPose::at(from),
    ));
}

/// One tick of every monster projectile (every machine: clients move what they received, the
/// server also writes the hits).
pub(crate) fn fly_monster_projectiles(world: &mut World) {
    fly_projectiles(
        world,
        ProjectileSource::Monster,
        Color::srgb(0.55, 0.9, 0.3),
    );
}

/// How a monster's glob looks: a small glowing ball in its monster's colour, hidden once it ended
/// (the flight plays the splash). Render only.
pub(crate) fn dress_monster_projectiles(
    projectiles: Query<(Entity, Ref<Projectile>)>,
    monsters: Query<(&Name, &Monster)>,
    config: Res<MonstersConfig>,
    client: Res<NetLocalClient>,
    mut commands: Commands,
) {
    for (entity, projectile) in &projectiles {
        if projectile.source != ProjectileSource::Monster {
            continue;
        }
        if projectile.is_added() {
            let shot = shot_of(&monsters, &config, &projectile.shooter);
            let (color, glow) = shot.map_or((Color::srgb(0.55, 0.9, 0.3), 2.0), |shot| {
                (
                    Color::srgb(shot.color[0], shot.color[1], shot.color[2]),
                    shot.glow,
                )
            });
            commands.entity(entity).insert(SphereVisual {
                radius: projectile.radius,
                color,
                glow,
            });
            if client.0.is_some() {
                commands.entity(entity).insert(RemoteInterpolation);
            } else {
                commands.entity(entity).insert(RenderSmoothing::default());
            }
        }
        if projectile.is_changed() {
            if projectile.ended > 0 {
                commands.entity(entity).insert(HideVisuals);
            } else {
                commands.entity(entity).remove::<HideVisuals>();
            }
        }
    }
}

/// The projectile data of the monster named `shooter` (`None` once that monster is gone: its glob
/// keeps the default colour for the rest of its flight).
fn shot_of<'a>(
    monsters: &Query<(&Name, &Monster)>,
    config: &'a MonstersConfig,
    shooter: &str,
) -> Option<&'a MonsterProjectile> {
    let kind = monsters
        .iter()
        .find(|(name, _)| name.as_str() == shooter)
        .map(|(_, monster)| monster.kind.clone())?;
    config
        .kind(&kind)?
        .ranged
        .as_ref()
        .map(|ranged| &ranged.projectile)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn spit() -> MonsterProjectile {
        MonsterProjectile {
            muzzle_forward: 0.375,
            muzzle_side: 0.0,
            muzzle_height: 0.141,
            launch_pitch_degrees: 2.0,
            launch_yaw_degrees: 0.0,
            speed: 9.0,
            radius: 0.09,
            flight: 14.0,
            color: [0.55, 0.9, 0.3],
            glow: 2.5,
        }
    }

    #[test]
    fn the_glob_leaves_the_muzzle_in_front_of_the_monster_along_its_aim() {
        // Facing 0 looks along -z (the game's convention).
        let (from, direction) = muzzle(&spit(), Vec3::ZERO, 0.0);
        assert!((from.z + 0.375).abs() < 1e-5, "{from}");
        assert!((from.y - 0.141).abs() < 1e-5, "{from}");
        assert!(from.x.abs() < 1e-6, "{from}");
        assert!(direction.z < -0.99 && direction.y > 0.0, "{direction}");
        // Turned a quarter: the muzzle and the aim turn with it.
        let (from, direction) = muzzle(&spit(), Vec3::ZERO, std::f32::consts::FRAC_PI_2);
        assert!((from.x + 0.375).abs() < 1e-5, "{from}");
        assert!(direction.x < -0.99, "{direction}");
    }

    #[test]
    fn a_sideways_socket_and_a_pitch_turn_the_launch() {
        let mut shot = spit();
        shot.muzzle_side = 0.2;
        shot.launch_yaw_degrees = 90.0;
        shot.launch_pitch_degrees = 0.0;
        let (from, direction) = muzzle(&shot, Vec3::ZERO, 0.0);
        // Facing 0 looks along -z, so the monster's left is -x.
        assert!((from.x + 0.2).abs() < 1e-5, "{from}");
        assert!(direction.x < -0.99, "{direction}");
    }
}
