//! A kind's special on a marked spot (the Ironclaw Mole's Burrowing Ambush, 2026-12-06), built from
//! reusable parts so the other mini-bosses' marked attacks (Cave-In, Crushing Leap) are data:
//! a **marked location** locked at the start, its **cracked-ground telegraph**, an optional
//! **relocation** (moved to the mark while it cannot be hit) and a **circular hit** on the mark.
//!
//! Rules (`docs/modules/monsters.md`, "Specials", lists them in words):
//! - **Start** (`brain::decide`): its target between `min_range` and `max_range` and its cooldown
//!   over. The server marks the target's feet in that tick ([`MonsterMark`], shared) and never moves
//!   the mark after, so the player can read it and leave.
//! - **Relocation** (where the game is decided, [`special_tick`], by the special's age in ticks):
//!   `Intangible` from `intangible_from`, a teleport to the mark at `move_at`, solid again at
//!   `intangible_until` (and at the latest at the hit).
//! - **Hit** at `hit_seconds` after the start (the special clips' hit time, the server's tick):
//!   every combatant whose middle is within `radius` of the mark on the ground plane, unless a
//!   wall stands between the mark's middle and its middle (the burst's rule, `burst::burst_hits`).
//!   The mark goes then; the cooldown is picked between its two numbers from the monster's name and
//!   special count ([`special_cooldown_seconds`]).
//! - **Telegraph** (render only, every machine, from the shared mode and mark): a circle of the
//!   hit's radius, its rim, and cracks from the middle growing to the rim as the hit nears
//!   ([`mark_cracks`]), from the start to the hit.

use std::collections::BTreeMap;
use std::time::Duration;

use bevy::math::ops;
use bevy::prelude::*;
use retreat_engine_api::{
    BoxVisual, DiscVisual, Intangible, NetState, PhysicsTeleport, RetiredEntity,
};
use retreat_gameplay_api::{CharacterSize, Health, ticks_from_seconds};
use serde::{Deserialize, Serialize};

use crate::animate::MonsterAnimator;
use crate::brain::{Brain, Mode};
use crate::{Monster, MonsterMarkTelegraph, MonsterSpecial, MonstersConfig};

/// Metres the telegraph lies above the floor (no flicker against it); the cracks a little above.
const MARK_LIFT: f32 = 0.03;
const CRACK_LIFT: f32 = 0.045;
/// Metres high a crack's box is.
const CRACK_HEIGHT: f32 = 0.02;
/// How much more solid the rim is than the circle.
const RIM_OPACITY_FACTOR: f32 = 3.0;
/// Segments per crack and how far each bends from the last (degrees).
const CRACK_SEGMENTS: u32 = 3;
const CRACK_BEND_DEGREES: f32 = 22.0;
/// The share of a crack's full length shown at the start (it grows to 1 at the hit).
const CRACK_START_SHARE: f32 = 0.3;

/// The spot a monster's special marked (shared; on the monster from the special's start to its
/// hit): the target's feet in the start tick.
#[derive(Component, Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct MonsterMark(pub Vec3);

impl NetState for MonsterMark {
    const ID: &'static str = "monsters.mark";
}

/// Marks a telegraph part of a special and the monster it belongs to (`assert.monster_mark`).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterMarkOf(pub Entity);

/// One straight piece of a crack: its middle (relative to the mark, on the ground plane), its
/// direction as a yaw about the up axis (0 runs along +Z) and its length.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct CrackPiece {
    pub middle: Vec3,
    pub yaw: f32,
    pub length: f32,
}

/// A number from `name` and `count`, the same on every machine and platform (FNV-1a). Pure.
fn mix(name: &str, count: u32) -> u32 {
    let mut hash: u32 = 0x811c_9dc5;
    for byte in name.bytes().chain(count.to_le_bytes()) {
        hash ^= u32::from(byte);
        hash = hash.wrapping_mul(0x0100_0193);
    }
    hash
}

/// Seconds from the `count`-th special of the monster `name` to the next: between the special's
/// two cooldown numbers, from a hash of the name and count (alike on every run). Pure.
pub fn special_cooldown_seconds(special: &MonsterSpecial, name: &str, count: u32) -> f32 {
    let [low, high] = special.cooldown_seconds;
    let share = (mix(name, count) % 1001) as f32 / 1000.0;
    low + (high - low) * share
}

/// The cracks of a mark of `radius` at `progress` (0 at the special's start, 1 at its hit): each
/// of the telegraph's `cracks` runs out from the middle in [`CRACK_SEGMENTS`] pieces bending left
/// and right, evenly spread round the circle, and reaches the rim's inside at the hit. Pure.
pub fn mark_cracks(
    telegraph: &MonsterMarkTelegraph,
    radius: f32,
    progress: f32,
) -> Vec<CrackPiece> {
    let reach = (radius - telegraph.rim).max(0.0);
    let grown = CRACK_START_SHARE + (1.0 - CRACK_START_SHARE) * progress.clamp(0.0, 1.0);
    let piece = reach * grown / CRACK_SEGMENTS as f32;
    let mut pieces = Vec::new();
    for crack in 0..telegraph.cracks {
        let mut yaw = std::f32::consts::TAU * crack as f32 / telegraph.cracks as f32;
        let mut from = Vec3::ZERO;
        for segment in 0..CRACK_SEGMENTS {
            let side = if (crack + segment) % 2 == 0 {
                1.0
            } else {
                -1.0
            };
            if segment > 0 {
                yaw += side * CRACK_BEND_DEGREES.to_radians();
            }
            let direction = Vec3::new(ops::sin(yaw), 0.0, ops::cos(yaw));
            let to = from + direction * piece;
            pieces.push(CrackPiece {
                middle: (from + to) / 2.0,
                yaw,
                length: piece,
            });
            from = to;
        }
    }
    pieces
}

/// What the special does this tick where the game is decided (after `think` wrote the brain):
/// the mark shared, the relocation and, at `hit`, the damage on the mark. `body` is the monster's
/// size, `mode` its mode after this tick's decision.
pub(crate) fn special_tick(
    world: &mut World,
    entity: Entity,
    special: &MonsterSpecial,
    body: CharacterSize,
    mode: Mode,
    hit: bool,
    timestep: Duration,
) {
    let Some(brain) = world.get::<Brain>(entity).cloned() else {
        return;
    };
    let Some(mark) = brain.mark else {
        return;
    };
    let age = brain.windup_age;
    if mode == Mode::Special {
        if world.get::<MonsterMark>(entity) != Some(&MonsterMark(mark)) {
            world.entity_mut(entity).insert(MonsterMark(mark));
        }
        if let Some(relocate) = special.relocate {
            let ticks = |seconds: f32| ticks_from_seconds(seconds, timestep);
            if age == ticks(relocate.intangible_from) {
                world.entity_mut(entity).insert(Intangible);
            }
            if age == ticks(relocate.move_at) {
                let middle = mark + Vec3::Y * (body.height / 2.0);
                world.entity_mut(entity).insert(PhysicsTeleport(middle));
                if let Some(mut brain) = world.get_mut::<Brain>(entity) {
                    brain.relocated = Some((age, mark));
                }
            }
            if age == ticks(relocate.intangible_until) {
                world.entity_mut(entity).remove::<Intangible>();
            }
        }
        return;
    }
    if !hit {
        return;
    }
    if let Some(mut brain) = world.get_mut::<Brain>(entity) {
        brain.releases.push(age);
        brain.mark = None;
    }
    let mut entity_mut = world.entity_mut(entity);
    entity_mut.remove::<MonsterMark>();
    if special.relocate.is_some() {
        entity_mut.remove::<Intangible>();
    }
    let damage = crate::scaled(
        special.damage,
        world
            .get::<crate::life::Strength>(entity)
            .map_or(1.0, |strength| strength.0),
    );
    let middle = mark + Vec3::Y * (body.height / 2.0);
    crate::burst::burst_hits(world, entity, middle, mark, special.radius, damage);
}

/// The parts of one monster's mark telegraph (local, render only): the circle, its rim, then the
/// crack pieces in [`mark_cracks`]'s order.
#[derive(Debug, Clone, Default)]
pub(crate) struct MarkParts(Vec<Entity>);

fn rgb(color: [f32; 3]) -> Color {
    Color::srgb(color[0], color[1], color[2])
}

/// Seconds since the special began on this machine, from the animator (0 without one).
fn special_progress(animator: Option<&MonsterAnimator>, special: &MonsterSpecial) -> f32 {
    animator
        .and_then(|animator| animator.special_seconds)
        .map_or(0.0, |seconds| {
            (seconds / special.hit_seconds).clamp(0.0, 1.0)
        })
}

/// Draws each special's mark telegraph from its start to its hit and takes it away after (every
/// machine).
// A system: its queries are its input.
#[allow(clippy::type_complexity)]
pub(crate) fn show_marks(
    monsters: Query<
        (
            Entity,
            &Name,
            &Monster,
            Option<&MonsterMark>,
            Option<&Health>,
            Option<&MonsterAnimator>,
        ),
        Without<RetiredEntity>,
    >,
    config: Res<MonstersConfig>,
    mut shown: Local<BTreeMap<Entity, MarkParts>>,
    mut discs: Query<(&mut Transform, &mut DiscVisual), (With<MonsterMarkOf>, Without<Monster>)>,
    mut boxes: Query<
        (&mut Transform, &mut BoxVisual),
        (With<MonsterMarkOf>, Without<Monster>, Without<DiscVisual>),
    >,
    mut commands: Commands,
) {
    let mut wanted = BTreeMap::new();
    for (entity, name, monster, mark, health, animator) in &monsters {
        let Some(special) = config.kind(&monster.kind).and_then(|kind| kind.special) else {
            continue;
        };
        let Some(MonsterMark(mark)) = mark.copied() else {
            continue;
        };
        if monster.mode != Mode::Special || health.is_some_and(|health| !health.is_alive()) {
            continue;
        }
        let telegraph = special.telegraph;
        let color = rgb(telegraph.color);
        let circle = DiscVisual {
            radius: special.radius,
            inner_radius: 0.0,
            color,
            opacity: telegraph.opacity,
        };
        let rim = DiscVisual {
            radius: special.radius,
            inner_radius: special.radius - telegraph.rim,
            color,
            opacity: (telegraph.opacity * RIM_OPACITY_FACTOR).min(1.0),
        };
        let ground = mark + Vec3::Y * MARK_LIFT;
        let cracks = mark_cracks(
            &telegraph,
            special.radius,
            special_progress(animator, &special),
        );
        let crack_box = |piece: &CrackPiece| {
            (
                Transform::from_translation(mark + Vec3::Y * CRACK_LIFT + piece.middle)
                    .with_rotation(Quat::from_rotation_y(piece.yaw)),
                BoxVisual {
                    size: Vec3::new(telegraph.crack_width, CRACK_HEIGHT, piece.length),
                    color: rgb(telegraph.crack_color),
                    glow: telegraph.crack_glow,
                },
            )
        };
        let parts = match shown.get(&entity) {
            Some(parts) => parts.clone(),
            None => {
                let mut parts = Vec::new();
                for (part, disc) in [("circle", circle), ("rim", rim)] {
                    parts.push(
                        commands
                            .spawn((
                                Name::new(format!("{name}/mark_{part}")),
                                Transform::from_translation(ground),
                                disc,
                                MonsterMarkOf(entity),
                            ))
                            .id(),
                    );
                }
                for (index, piece) in cracks.iter().enumerate() {
                    let (transform, visual) = crack_box(piece);
                    parts.push(
                        commands
                            .spawn((
                                Name::new(format!("{name}/mark_crack_{index}")),
                                transform,
                                visual,
                                MonsterMarkOf(entity),
                            ))
                            .id(),
                    );
                }
                MarkParts(parts)
            }
        };
        for (part, disc) in parts.0.iter().zip([circle, rim]) {
            if let Ok((mut transform, mut visual)) = discs.get_mut(*part) {
                if transform.translation != ground {
                    transform.translation = ground;
                }
                if *visual != disc {
                    *visual = disc;
                }
            }
        }
        for (part, piece) in parts.0.iter().skip(2).zip(&cracks) {
            if let Ok((mut transform, mut visual)) = boxes.get_mut(*part) {
                let (wanted_transform, wanted_visual) = crack_box(piece);
                if *transform != wanted_transform {
                    *transform = wanted_transform;
                }
                if *visual != wanted_visual {
                    *visual = wanted_visual;
                }
            }
        }
        wanted.insert(entity, parts);
    }
    for (monster, parts) in shown.iter() {
        if !wanted.contains_key(monster) {
            for part in &parts.0 {
                commands.entity(*part).despawn();
            }
        }
    }
    *shown = wanted;
}

#[cfg(test)]
mod tests {
    use super::*;

    fn telegraph() -> MonsterMarkTelegraph {
        MonsterMarkTelegraph {
            color: [0.5, 0.4, 0.3],
            opacity: 0.3,
            rim: 0.12,
            cracks: 6,
            crack_color: [1.0, 0.4, 0.1],
            crack_glow: 1.5,
            crack_width: 0.06,
        }
    }

    #[test]
    fn cracks_grow_from_the_middle_to_the_rim_by_the_hit() {
        let at_start = mark_cracks(&telegraph(), 2.0, 0.0);
        let at_hit = mark_cracks(&telegraph(), 2.0, 1.0);
        assert_eq!(at_hit.len(), 6 * CRACK_SEGMENTS as usize);
        let reach = |pieces: &[CrackPiece]| {
            pieces
                .iter()
                .map(|piece| {
                    let half = Vec3::new(ops::sin(piece.yaw), 0.0, ops::cos(piece.yaw))
                        * piece.length
                        / 2.0;
                    (piece.middle + half).length()
                })
                .fold(0.0_f32, f32::max)
        };
        // Bent cracks end a little inside their length; none ever passes the rim.
        assert!(reach(&at_hit) <= 2.0 - 0.12 + 1e-4, "{}", reach(&at_hit));
        assert!(reach(&at_hit) > 1.6, "{}", reach(&at_hit));
        assert!(reach(&at_start) < 0.35 * 2.0, "{}", reach(&at_start));
        // Evenly spread: the first pieces point round the circle.
        let first: Vec<f32> = at_hit
            .chunks(CRACK_SEGMENTS as usize)
            .map(|crack| crack[0].yaw)
            .collect();
        assert!((first[1] - first[0] - std::f32::consts::TAU / 6.0).abs() < 1e-5);
    }

    #[test]
    fn the_cooldown_lies_between_its_two_numbers_and_varies_by_use() {
        let special = MonsterSpecial {
            damage: 10,
            min_range: 3.0,
            max_range: 10.0,
            hit_seconds: 2.0,
            recover_seconds: 1.2,
            cooldown_seconds: [8.0, 14.0],
            radius: 2.0,
            telegraph: telegraph(),
            relocate: None,
        };
        let picks: Vec<f32> = (0..20)
            .map(|count| special_cooldown_seconds(&special, "monster_mole_1", count))
            .collect();
        assert!(
            picks.iter().all(|pick| (8.0..=14.0).contains(pick)),
            "{picks:?}"
        );
        assert!(
            picks.iter().any(|pick| (pick - picks[0]).abs() > 0.5),
            "{picks:?}"
        );
        assert_eq!(
            special_cooldown_seconds(&special, "monster_mole_1", 3),
            picks[3],
            "alike on every run"
        );
    }
}
