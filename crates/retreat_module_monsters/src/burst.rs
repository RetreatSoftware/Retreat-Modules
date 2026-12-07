//! An area kind's burst (the Crystal Crawler's Crystal Burst, 2026-12-06): who it hurts, the
//! ground telegraph during its wind-up and the fragments at its hit.
//!
//! Rules (`docs/modules/monsters.md` lists them in words):
//! - **Hit** (where the game is decided, `brain::think`, in the tick the wind-up ends, which is the
//!   attack clip's hit time): every combatant the monster may harm whose middle is within
//!   [`crate::MonsterArea::radius`] of the monster's feet on the ground plane ([`in_burst`]) takes the
//!   attack's damage, unless a ray from the monster's middle to its middle meets a body that is not
//!   a combatant first (a wall). Players are judged where they are at that tick, so one who left
//!   the circle during the wind-up is safe. A raised guard facing the monster blocks it (judged by
//!   `crawler_health`, like any hit from that side).
//! - **Telegraph** (render only, every machine, from the shared [`Monster::mode`]): while the
//!   monster winds up, three level discs lie on the ground at its feet (the circle, its rim, and a
//!   disc growing to the rim as the attack clip nears its hit time); they go when the wind-up ends.
//! - **Fragments** (render only, every machine, from the shared swing count; the first sight is
//!   silent): a ring of [`MonsterFragments::count`] glowing balls leaves the socket's release point
//!   and flies outward, then goes. Nothing is sent: every machine derives them.

use std::collections::BTreeMap;

use bevy::math::ops;
use bevy::prelude::*;
use retreat_combat_kit::{dead_combatants, may_harm};
use retreat_engine_api::{DiscVisual, Intangible, RayCast, RetiredEntity, SphereVisual, cast_ray};
use retreat_gameplay_api::{
    CharacterSize, CombatFaction, Health, HitKind, HitRequested, LookAngles, horizontal_axes,
};

use crate::animate::{MonsterAnimator, attack_phase_progress};
use crate::brain::Mode;
use crate::{Monster, MonsterFragments, MonstersConfig};

/// Metres the telegraph lies above the floor (no flicker against it).
const TELEGRAPH_LIFT: f32 = 0.03;
/// How much more solid the rim and the growing disc are than the circle.
const RIM_OPACITY_FACTOR: f32 = 3.0;
const GROWING_OPACITY_FACTOR: f32 = 1.8;
/// A ray this much short of a target's middle still counts as reaching it.
const WALL_TOLERANCE: f32 = 0.05;

/// Whether a body whose middle is at `middle` is inside a burst of `radius` around `feet`, on the
/// ground plane. Pure.
pub fn in_burst(feet: Vec3, radius: f32, middle: Vec3) -> bool {
    feet.xz().distance(middle.xz()) <= radius
}

/// Where each fragment leaves and how it flies (velocity, m/s), for a monster standing at `feet`
/// facing `yaw`: a ring evenly spaced, the first straight ahead, each tilted up by the pitch. Pure.
pub fn fragment_flights(fragments: &MonsterFragments, feet: Vec3, yaw: f32) -> Vec<(Vec3, Vec3)> {
    let (forward, right) = horizontal_axes(yaw);
    let left = -right;
    let from = feet
        + forward * fragments.from_forward
        + left * fragments.from_side
        + Vec3::Y * fragments.from_height;
    let pitch = fragments.pitch_degrees.to_radians();
    (0..fragments.count)
        .map(|index| {
            let turn = std::f32::consts::TAU * index as f32 / fragments.count as f32;
            let flat = Quat::from_axis_angle(Vec3::Y, turn) * forward;
            let direction = flat * ops::cos(pitch) + Vec3::Y * ops::sin(pitch);
            (from, direction * fragments.speed)
        })
        .collect()
}

/// The burst of `attacker` (from `middle`, round `feet`, of `radius`) lands now; also a
/// special's hit on its mark (`special.rs`): one `HitRequested`
/// per combatant inside and not behind a wall; returns them, sorted by name. Where the game is
/// decided.
pub(crate) fn burst_hits(
    world: &mut World,
    attacker: Entity,
    middle: Vec3,
    feet: Vec3,
    radius: f32,
    damage: u32,
) -> Vec<Entity> {
    area_hits(world, attacker, &[(middle, feet)], radius, damage)
}

/// The hit of several circles at once (a special's marked spots, `special.rs`): each `(middle,
/// feet)` circle of `radius` hurts the combatants inside it that no wall hides from its middle,
/// and **a combatant inside several is hit once** (one `HitRequested`, from the first circle that
/// reaches it). Returns them, sorted by name. Where the game is decided.
pub(crate) fn area_hits(
    world: &mut World,
    attacker: Entity,
    circles: &[(Vec3, Vec3)],
    radius: f32,
    damage: u32,
) -> Vec<Entity> {
    area_hits_where(world, attacker, damage, &[], |at| {
        circles
            .iter()
            .filter(|(_, feet)| in_burst(*feet, radius, at))
            .map(|(middle, _)| *middle)
            .collect()
    })
}

/// The hit of an area of any shape (a special's circles, box or shockwave, `special.rs`): `reach`
/// gives, for a combatant's middle, the points its hit may come from (empty: outside every part);
/// it is hurt from the first of them no wall hides it from, unless it is in `already` (each
/// combatant once per special). Returns
/// those hurt, sorted by name. Where the game is decided.
pub(crate) fn area_hits_where(
    world: &mut World,
    attacker: Entity,
    damage: u32,
    already: &[Entity],
    reach: impl Fn(Vec3) -> Vec<Vec3>,
) -> Vec<Entity> {
    let mut query = world.query_filtered::<(Entity, &Name, &Transform), (
        With<CombatFaction>,
        Without<RetiredEntity>,
        Without<Intangible>,
    )>();
    let mut combatants: Vec<(String, Entity, Vec3)> = query
        .iter(world)
        .map(|(entity, name, transform)| (name.to_string(), entity, transform.translation))
        .collect();
    combatants.sort_by(|a, b| a.0.cmp(&b.0));
    // Combatants never shield each other: only walls (any other body) stop the hit.
    let mut exclude: Vec<Entity> = combatants.iter().map(|(_, entity, _)| *entity).collect();
    exclude.extend(dead_combatants(world));
    let mut hit = Vec::new();
    for (_, target, at) in combatants {
        if target == attacker
            || already.contains(&target)
            || !may_harm(world, Some(attacker), target)
        {
            continue;
        }
        let sources = reach(at);
        let Some(from) = sources
            .into_iter()
            .find(|from| !behind_a_wall(world, *from, at, &exclude))
        else {
            continue;
        };
        world.write_message(HitRequested {
            target,
            attacker: Some(attacker),
            amount: damage,
            kind: HitKind::Melee,
            from,
        });
        hit.push(target);
    }
    hit
}

/// Whether a body that is not a combatant stands between `from` and `to`.
fn behind_a_wall(world: &mut World, from: Vec3, to: Vec3, exclude: &[Entity]) -> bool {
    let offset = to - from;
    let distance = offset.length();
    let Some(direction) = offset.try_normalize() else {
        return false;
    };
    cast_ray(
        world,
        &RayCast {
            origin: from,
            direction,
            max_distance: distance,
            exclude: exclude.to_vec(),
        },
    )
    .is_some_and(|wall| wall.distance < distance - WALL_TOLERANCE)
}

/// The three discs of one monster's telegraph (local, render only).
#[derive(Debug, Clone, Copy)]
pub(crate) struct TelegraphDiscs {
    circle: Entity,
    rim: Entity,
    growing: Entity,
}

/// Marks a telegraph disc and the monster it belongs to (`assert.monster_telegraph`).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterTelegraphOf(pub Entity);

/// A flying fragment of a burst (local, render only).
#[derive(Component, Debug, Clone, PartialEq)]
pub struct BurstFragment {
    /// The monster that burst.
    pub monster: Entity,
    pub velocity: Vec3,
    pub seconds_left: f32,
}

fn rgb(color: [f32; 3]) -> Color {
    Color::srgb(color[0], color[1], color[2])
}

/// Shows each winding-up area monster's ground telegraph and takes it away when the wind-up ends
/// (every machine). The growing disc follows the attack clip's progress to its hit time (none
/// without an animated model).
// A system: its queries are its input.
#[allow(clippy::type_complexity)]
pub(crate) fn show_telegraphs(
    monsters: Query<
        (
            Entity,
            &Name,
            &Monster,
            &Transform,
            Option<&Health>,
            Option<&MonsterAnimator>,
        ),
        Without<RetiredEntity>,
    >,
    config: Res<MonstersConfig>,
    size: Res<CharacterSize>,
    mut shown: Local<BTreeMap<Entity, TelegraphDiscs>>,
    mut discs: Query<
        (&mut Transform, &mut DiscVisual),
        (With<MonsterTelegraphOf>, Without<Monster>),
    >,
    mut commands: Commands,
) {
    let mut wanted = BTreeMap::new();
    for (entity, name, monster, transform, health, animator) in &monsters {
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        let Some(area) = kind.area else {
            continue;
        };
        if monster.mode != Mode::Windup || health.is_some_and(|health| !health.is_alive()) {
            continue;
        }
        let feet = kind.body(*size).feet(transform.translation) + Vec3::Y * TELEGRAPH_LIFT;
        let progress = config
            .model_of(kind)
            .zip(animator)
            .and_then(|(model, animator)| attack_phase_progress(&model.clips, animator))
            .unwrap_or(0.0);
        let telegraph = area.telegraph;
        let color = rgb(telegraph.color);
        let circle = DiscVisual {
            radius: area.radius,
            inner_radius: 0.0,
            color,
            opacity: telegraph.opacity,
        };
        let rim = DiscVisual {
            radius: area.radius,
            inner_radius: area.radius - telegraph.rim,
            color,
            opacity: (telegraph.opacity * RIM_OPACITY_FACTOR).min(1.0),
        };
        // A disc of radius 0 is invalid: the growing one starts at a hair.
        let growing = DiscVisual {
            radius: (area.radius * progress).max(0.01),
            inner_radius: 0.0,
            color,
            opacity: (telegraph.opacity * GROWING_OPACITY_FACTOR).min(1.0),
        };
        let at = Transform::from_translation(feet);
        let entities = match shown.get(&entity) {
            Some(entities) => *entities,
            None => {
                let mut spawn = |part: &str, disc: DiscVisual| {
                    commands
                        .spawn((
                            Name::new(format!("{name}/telegraph_{part}")),
                            at,
                            disc,
                            MonsterTelegraphOf(entity),
                        ))
                        .id()
                };
                TelegraphDiscs {
                    circle: spawn("circle", circle),
                    rim: spawn("rim", rim),
                    growing: spawn("growing", growing),
                }
            }
        };
        for (disc_entity, disc) in [
            (entities.circle, circle),
            (entities.rim, rim),
            (entities.growing, growing),
        ] {
            if let Ok((mut transform, mut visual)) = discs.get_mut(disc_entity) {
                if transform.translation != feet {
                    transform.translation = feet;
                }
                if *visual != disc {
                    *visual = disc;
                }
            }
        }
        wanted.insert(entity, entities);
    }
    for (monster, entities) in shown.iter() {
        if !wanted.contains_key(monster) {
            for disc in [entities.circle, entities.rim, entities.growing] {
                commands.entity(disc).despawn();
            }
        }
    }
    *shown = wanted;
}

/// Throws each area monster's fragments when its swing count rises (every machine; the first sight
/// of a monster throws nothing), and flies and ends them.
// A system: its queries are its input.
#[allow(clippy::type_complexity)]
pub(crate) fn throw_fragments(
    monsters: Query<
        (Entity, &Name, &Monster, &Transform, Option<&LookAngles>),
        Without<RetiredEntity>,
    >,
    mut fragments: Query<(Entity, &mut Transform, &mut BurstFragment), Without<Monster>>,
    config: Res<MonstersConfig>,
    size: Res<CharacterSize>,
    time: Res<Time>,
    mut seen: Local<BTreeMap<Entity, u32>>,
    mut commands: Commands,
) {
    let dt = time.delta_secs();
    for (entity, mut transform, mut fragment) in &mut fragments {
        fragment.seconds_left -= dt;
        if fragment.seconds_left <= 0.0 {
            commands.entity(entity).despawn();
        } else {
            transform.translation += fragment.velocity * dt;
        }
    }
    let mut now = BTreeMap::new();
    for (entity, name, monster, transform, look) in &monsters {
        now.insert(entity, monster.swings);
        let rose = seen
            .get(&entity)
            .is_some_and(|before| monster.swings > *before);
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        let Some(area) = kind.area else {
            continue;
        };
        if !rose {
            continue;
        }
        let pieces = area.fragments;
        let feet = kind.body(*size).feet(transform.translation);
        let yaw = look.map_or(0.0, |look| look.yaw);
        let seconds = pieces.flight / pieces.speed;
        for (index, (from, velocity)) in
            fragment_flights(&pieces, feet, yaw).into_iter().enumerate()
        {
            commands.spawn((
                Name::new(format!("{name}/fragment_{}_{index}", monster.swings)),
                Transform::from_translation(from),
                SphereVisual {
                    radius: pieces.radius,
                    color: rgb(pieces.color),
                    glow: pieces.glow,
                },
                BurstFragment {
                    monster: entity,
                    velocity,
                    seconds_left: seconds,
                },
            ));
        }
    }
    *seen = now;
}

#[cfg(test)]
mod tests {
    use super::*;

    fn shards() -> MonsterFragments {
        MonsterFragments {
            from_forward: -0.135,
            from_side: 0.0,
            from_height: 0.61,
            count: 8,
            speed: 6.0,
            pitch_degrees: 15.0,
            radius: 0.06,
            flight: 2.5,
            color: [0.6, 0.85, 1.0],
            glow: 3.0,
        }
    }

    #[test]
    fn the_circle_counts_on_the_ground_plane_from_the_feet() {
        let feet = Vec3::new(1.0, 0.0, 1.0);
        assert!(in_burst(feet, 2.5, Vec3::new(3.4, 0.9, 1.0)));
        assert!(
            in_burst(feet, 2.5, Vec3::new(1.0, 5.0, 3.5)),
            "height does not count"
        );
        assert!(!in_burst(feet, 2.5, Vec3::new(3.6, 0.9, 1.0)));
    }

    #[test]
    fn fragments_leave_the_socket_in_an_even_ring_outward_and_up() {
        // Facing 0 looks along -z: the socket 0.135 m behind the middle is at +z.
        let flights = fragment_flights(&shards(), Vec3::ZERO, 0.0);
        assert_eq!(flights.len(), 8);
        let (from, first) = flights[0];
        assert!(
            (from.z - 0.135).abs() < 1e-5 && (from.y - 0.61).abs() < 1e-5,
            "{from}"
        );
        assert!(
            first.z < 0.0 && first.y > 0.0,
            "the first flies ahead and up: {first}"
        );
        assert!((first.length() - 6.0).abs() < 1e-4);
        let sum: Vec3 = flights
            .iter()
            .map(|(_, velocity)| velocity.with_y(0.0))
            .sum();
        assert!(sum.length() < 1e-3, "an even ring cancels out: {sum}");
    }
}
