//! A kind's special on marked spots (the Ironclaw Mole's Burrowing Ambush, 2026-12-06; the Lost
//! Foreman's Cave-In, 2026-12-07), built from reusable parts so the other mini-bosses' marked
//! attacks are data: **marked locations** locked at the start, their **cracked-ground telegraph**
//! (with optional **falling rocks**), an optional **relocation** (moved to the mark while it cannot
//! be hit) and a **circular hit** on every spot.
//!
//! Rules (`docs/modules/monsters.md`, "Specials", lists them in words):
//! - **Start** (`brain::decide`): its target between `min_range` and `max_range` and its cooldown
//!   over. The server marks the target's feet in that tick, and with [`MonsterSpecialSpots`] the feet of
//!   the nearest other living players within `max_range` in its area, up to `max_marked`
//!   ([`marked_players`]; [`MonsterMark`], shared). The marks never move after, so the players can
//!   read them and leave.
//! - **Spots** ([`special_spots`], every machine): each mark, plus with [`MonsterSpecialSpots`] its extra
//!   spots on the line from the monster through it (alternately beyond and before it, `spacing`
//!   apart). Derived from the shared marks and the monster's feet (it stands still through a
//!   special that has spots), so only the marks travel.
//! - **Relocation** (where the game is decided, [`special_tick`], by the special's age in ticks):
//!   `Intangible` from `intangible_from`, a teleport to the first mark at `move_at`, solid again at
//!   `intangible_until` (and at the latest at the hit). Never with spots.
//! - **Hit** at `hit_seconds` after the start (the special clips' hit time, the server's tick):
//!   every combatant whose middle is within `radius` of any spot on the ground plane, unless a wall
//!   stands between that spot's middle and its middle (the burst's rule); one hit per combatant
//!   however many spots it stands in (`burst::area_hits`). The marks go then; the cooldown is picked
//!   between its two numbers from the monster's name and special count ([`special_cooldown_seconds`]).
//! - **Telegraph** (render only, every machine, from the shared mode and marks): on every spot a
//!   circle of the hit's radius, its rim, and cracks from the middle growing to the rim as the hit
//!   nears ([`mark_cracks`]), from the start to the hit; with a [`MonsterRockfall`] its rocks fall
//!   onto every spot from `from_seconds` and touch the ground at the hit ([`falling_rocks`]).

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
use crate::{
    Monster, MonsterMarkTelegraph, MonsterRockfall, MonsterSpecial, MonsterSpecialSpots,
    MonstersConfig,
};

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
/// How far from a spot's middle the rocks fall, as a share of its radius (inside the circle).
const ROCK_SPREAD: f32 = 0.6;

/// The spots a monster's special marked (shared; on the monster from the special's start to its
/// hit): the players' feet in the start tick, the target's first.
#[derive(Component, Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct MonsterMark(pub Vec<Vec3>);

impl NetState for MonsterMark {
    const ID: &'static str = "monsters.mark";
}

/// Marks a telegraph part of a special and the monster it belongs to (`assert.monster_mark`).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterMarkOf(pub Entity);

/// Marks the circle of one spot of a special's telegraph (`assert.monster_marks` counts them).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterMarkCircle;

/// Marks a falling rock of a special's telegraph (`assert.monster_rocks` counts them).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterRock;

/// One straight piece of a crack: its middle (relative to the mark, on the ground plane), its
/// direction as a yaw about the up axis (0 runs along +Z) and its length.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct CrackPiece {
    pub middle: Vec3,
    pub yaw: f32,
    pub length: f32,
}

/// One falling rock: where its middle is (relative to the spot's ground), its yaw and its size.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RockPiece {
    pub offset: Vec3,
    pub yaw: f32,
    pub size: f32,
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

fn flat(point: Vec3) -> Vec2 {
    Vec2::new(point.x, point.z)
}

/// Which players a special marks (their middles), the target first: without `spots` only the
/// target; with them also the nearest other `players` within `max_range` of `monster` on the
/// ground plane, up to `max_marked` in all. `players` are the living players of the monster's
/// area (the target among them). Pure.
pub fn marked_players(
    spots: Option<&MonsterSpecialSpots>,
    max_range: f32,
    monster: Vec3,
    target: Vec3,
    players: &[Vec3],
) -> Vec<Vec3> {
    let mut marked = vec![target];
    let Some(spots) = spots else {
        return marked;
    };
    let mut others: Vec<(f32, Vec3)> = players
        .iter()
        .filter(|at| **at != target)
        .map(|at| (flat(*at).distance(flat(monster)), *at))
        .filter(|(distance, _)| *distance <= max_range)
        .collect();
    others.sort_by(|a, b| a.0.total_cmp(&b.0));
    marked.extend(
        others
            .into_iter()
            .take(spots.max_marked.saturating_sub(1) as usize)
            .map(|(_, at)| at),
    );
    marked
}

/// Every spot a special hits: each mark, followed with `spots` by its `extra_per_mark` extras on
/// the line from `monster` (its feet) through the mark: beyond it, before it, two beyond, two
/// before, and so on, `spacing` apart, at the mark's height. A mark on the monster's own spot runs
/// its line along +Z. Pure.
pub fn special_spots(
    spots: Option<&MonsterSpecialSpots>,
    monster: Vec3,
    marks: &[Vec3],
) -> Vec<Vec3> {
    let mut all = Vec::new();
    for mark in marks {
        all.push(*mark);
        let Some(spots) = spots else {
            continue;
        };
        let line = (flat(*mark) - flat(monster))
            .try_normalize()
            .unwrap_or(Vec2::Y);
        for extra in 1..=spots.extra_per_mark {
            let steps = extra.div_ceil(2) as f32;
            let side = if extra % 2 == 1 { 1.0 } else { -1.0 };
            let offset = line * spots.spacing * steps * side;
            all.push(*mark + Vec3::new(offset.x, 0.0, offset.y));
        }
    }
    all
}

/// How far a player standing at `from` must walk (on the ground plane) to stand outside every spot
/// of `radius`: the shortest of 32 directions, searched in 5 cm steps up to 20 m. Pure; the
/// "never more than can be dodged" rule's measure.
pub fn escape_distance(spots: &[Vec3], radius: f32, from: Vec3) -> f32 {
    const DIRECTIONS: u32 = 32;
    const STEP: f32 = 0.05;
    let inside = |point: Vec2| {
        spots
            .iter()
            .any(|spot| flat(*spot).distance(point) <= radius)
    };
    let mut best = f32::INFINITY;
    for index in 0..DIRECTIONS {
        let angle = std::f32::consts::TAU * index as f32 / DIRECTIONS as f32;
        let direction = Vec2::new(ops::cos(angle), ops::sin(angle));
        let mut walked = 0.0;
        while walked <= 20.0 {
            if !inside(flat(from) + direction * walked) {
                best = best.min(walked);
                break;
            }
            walked += STEP;
        }
    }
    best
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

/// The rocks falling onto one spot of `radius`, `seconds` after the special's start: none before
/// the rockfall's `from_seconds` or from the hit on; between, `rocks` boxes spread inside the
/// circle (a sunflower spiral), each falling from `height` with a quickening fall (the height
/// left is `height * (1 - share^2)`), its bottom touching the ground at the hit. Pure.
pub fn falling_rocks(
    rockfall: &MonsterRockfall,
    radius: f32,
    seconds: f32,
    hit_seconds: f32,
) -> Vec<RockPiece> {
    if seconds < rockfall.from_seconds || seconds >= hit_seconds {
        return Vec::new();
    }
    let share = (seconds - rockfall.from_seconds) / (hit_seconds - rockfall.from_seconds);
    let drop = rockfall.height * (1.0 - share * share);
    let golden = std::f32::consts::PI * (3.0 - 5.0_f32.sqrt());
    (0..rockfall.rocks)
        .map(|index| {
            let along = ((index as f32 + 0.5) / rockfall.rocks as f32).sqrt();
            let angle = golden * index as f32;
            let out = radius * ROCK_SPREAD * along;
            // Rocks differ a little in size and start a little apart in height.
            let size = rockfall.size * (0.75 + 0.5 * ((index * 7) % 5) as f32 / 4.0);
            let stagger = rockfall.height * 0.15 * ((index * 3) % 4) as f32 / 3.0 * (1.0 - share);
            RockPiece {
                offset: Vec3::new(
                    ops::sin(angle) * out,
                    drop + stagger + size / 2.0,
                    ops::cos(angle) * out,
                ),
                yaw: angle * 1.7,
                size,
            }
        })
        .collect()
}

/// What the special does this tick where the game is decided (after `think` wrote the brain):
/// the marks shared, the relocation and, at `hit`, the damage on every spot. `body` is the
/// monster's size, `mode` its mode after this tick's decision.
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
    if brain.marks.is_empty() {
        return;
    }
    let age = brain.windup_age;
    if mode == Mode::Special {
        let shared = MonsterMark(brain.marks.clone());
        if world.get::<MonsterMark>(entity) != Some(&shared) {
            world.entity_mut(entity).insert(shared);
        }
        if let Some(relocate) = special.relocate {
            let mark = brain.marks[0];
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
        brain.marks.clear();
    }
    let feet = world
        .get::<Transform>(entity)
        .map_or(Vec3::ZERO, |transform| body.feet(transform.translation));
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
    let circles: Vec<(Vec3, Vec3)> = special_spots(special.spots.as_ref(), feet, &brain.marks)
        .into_iter()
        .map(|spot| (spot + Vec3::Y * (body.height / 2.0), spot))
        .collect();
    crate::burst::area_hits(world, entity, &circles, special.radius, damage);
}

/// One telegraph part to draw: its name's last part, where, what, and its markers.
#[derive(Debug, Clone, PartialEq)]
struct MarkPart {
    name: String,
    transform: Transform,
    visual: PartVisual,
}

#[derive(Debug, Clone, PartialEq)]
enum PartVisual {
    Circle(DiscVisual),
    Rim(DiscVisual),
    Crack(BoxVisual),
    Rock(BoxVisual),
}

/// The parts of one monster's mark telegraph (local, render only), in [`mark_parts`]' order, and
/// the part names they were spawned with (a changed list is spawned again).
#[derive(Debug, Clone, Default)]
pub(crate) struct MarkParts {
    entities: Vec<Entity>,
    names: Vec<String>,
}

fn rgb(color: [f32; 3]) -> Color {
    Color::srgb(color[0], color[1], color[2])
}

/// Seconds since the special began on this machine, from the animator (0 without one).
fn special_seconds(animator: Option<&MonsterAnimator>) -> f32 {
    animator
        .and_then(|animator| animator.special_seconds)
        .unwrap_or(0.0)
}

/// Every part of a special's telegraph at `seconds` after its start: per spot its circle, rim,
/// crack pieces and falling rocks. Pure.
fn mark_parts(special: &MonsterSpecial, spots: &[Vec3], seconds: f32) -> Vec<MarkPart> {
    let telegraph = special.telegraph;
    let color = rgb(telegraph.color);
    let progress = (seconds / special.hit_seconds).clamp(0.0, 1.0);
    let cracks = mark_cracks(&telegraph, special.radius, progress);
    let rocks = telegraph.rockfall.map_or(Vec::new(), |rockfall| {
        falling_rocks(&rockfall, special.radius, seconds, special.hit_seconds)
    });
    let mut parts = Vec::new();
    for (index, spot) in spots.iter().enumerate() {
        let ground = Transform::from_translation(*spot + Vec3::Y * MARK_LIFT);
        parts.push(MarkPart {
            name: format!("mark_{index}_circle"),
            transform: ground,
            visual: PartVisual::Circle(DiscVisual {
                radius: special.radius,
                inner_radius: 0.0,
                color,
                opacity: telegraph.opacity,
            }),
        });
        parts.push(MarkPart {
            name: format!("mark_{index}_rim"),
            transform: ground,
            visual: PartVisual::Rim(DiscVisual {
                radius: special.radius,
                inner_radius: special.radius - telegraph.rim,
                color,
                opacity: (telegraph.opacity * RIM_OPACITY_FACTOR).min(1.0),
            }),
        });
        for (crack, piece) in cracks.iter().enumerate() {
            parts.push(MarkPart {
                name: format!("mark_{index}_crack_{crack}"),
                transform: Transform::from_translation(*spot + Vec3::Y * CRACK_LIFT + piece.middle)
                    .with_rotation(Quat::from_rotation_y(piece.yaw)),
                visual: PartVisual::Crack(BoxVisual {
                    size: Vec3::new(telegraph.crack_width, CRACK_HEIGHT, piece.length),
                    color: rgb(telegraph.crack_color),
                    glow: telegraph.crack_glow,
                }),
            });
        }
        if let Some(rockfall) = telegraph.rockfall {
            for (rock, piece) in rocks.iter().enumerate() {
                parts.push(MarkPart {
                    name: format!("mark_{index}_rock_{rock}"),
                    transform: Transform::from_translation(*spot + piece.offset)
                        .with_rotation(Quat::from_rotation_y(piece.yaw)),
                    visual: PartVisual::Rock(BoxVisual {
                        size: Vec3::splat(piece.size),
                        color: rgb(rockfall.color),
                        glow: 0.0,
                    }),
                });
            }
        }
    }
    parts
}

/// Draws each special's telegraph on every spot from its start to its hit and takes it away after
/// (every machine).
// A system: its queries are its input.
#[allow(clippy::type_complexity)]
pub(crate) fn show_marks(
    monsters: Query<
        (
            Entity,
            &Name,
            &Monster,
            &Transform,
            Option<&MonsterMark>,
            Option<&Health>,
            Option<&MonsterAnimator>,
        ),
        Without<RetiredEntity>,
    >,
    config: Res<MonstersConfig>,
    players: Res<CharacterSize>,
    mut shown: Local<BTreeMap<Entity, MarkParts>>,
    mut discs: Query<(&mut Transform, &mut DiscVisual), (With<MonsterMarkOf>, Without<Monster>)>,
    mut boxes: Query<
        (&mut Transform, &mut BoxVisual),
        (With<MonsterMarkOf>, Without<Monster>, Without<DiscVisual>),
    >,
    mut commands: Commands,
) {
    let mut wanted = BTreeMap::new();
    for (entity, name, monster, transform, mark, health, animator) in &monsters {
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        let Some(special) = kind.special else {
            continue;
        };
        let Some(MonsterMark(marks)) = mark else {
            continue;
        };
        if monster.mode != Mode::Special || health.is_some_and(|health| !health.is_alive()) {
            continue;
        }
        let feet = kind.body(*players).feet(transform.translation);
        let spots = special_spots(special.spots.as_ref(), feet, marks);
        let parts = mark_parts(&special, &spots, special_seconds(animator));
        let names: Vec<String> = parts.iter().map(|part| part.name.clone()).collect();
        let entities = match shown.remove(&entity) {
            Some(kept) if kept.names == names => kept.entities,
            old => {
                // A new list of parts (the rocks begin, a spot more): spawned again.
                for part in old.map(|old| old.entities).unwrap_or_default() {
                    commands.entity(part).despawn();
                }
                parts
                    .iter()
                    .map(|part| {
                        let mut spawned = commands.spawn((
                            Name::new(format!("{name}/{}", part.name)),
                            part.transform,
                            MonsterMarkOf(entity),
                        ));
                        match &part.visual {
                            PartVisual::Circle(disc) => {
                                spawned.insert((*disc, MonsterMarkCircle));
                            }
                            PartVisual::Rim(disc) => {
                                spawned.insert(*disc);
                            }
                            PartVisual::Crack(visual) => {
                                spawned.insert(*visual);
                            }
                            PartVisual::Rock(visual) => {
                                spawned.insert((*visual, MonsterRock));
                            }
                        }
                        spawned.id()
                    })
                    .collect()
            }
        };
        for (part, wanted_part) in entities.iter().zip(&parts) {
            match &wanted_part.visual {
                PartVisual::Circle(disc) | PartVisual::Rim(disc) => {
                    if let Ok((mut at, mut visual)) = discs.get_mut(*part) {
                        if *at != wanted_part.transform {
                            *at = wanted_part.transform;
                        }
                        if *visual != *disc {
                            *visual = *disc;
                        }
                    }
                }
                PartVisual::Crack(wanted_box) | PartVisual::Rock(wanted_box) => {
                    if let Ok((mut at, mut visual)) = boxes.get_mut(*part) {
                        if *at != wanted_part.transform {
                            *at = wanted_part.transform;
                        }
                        if *visual != *wanted_box {
                            *visual = *wanted_box;
                        }
                    }
                }
            }
        }
        wanted.insert(entity, MarkParts { entities, names });
    }
    for (monster, parts) in shown.iter() {
        if !wanted.contains_key(monster) {
            for part in &parts.entities {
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
            rockfall: None,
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
            spots: None,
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

    fn cave_in_spots() -> MonsterSpecialSpots {
        MonsterSpecialSpots {
            max_marked: 3,
            extra_per_mark: 2,
            spacing: 2.2,
        }
    }

    #[test]
    fn the_target_and_the_nearest_players_in_range_are_marked() {
        let monster = Vec3::ZERO;
        let target = Vec3::new(0.0, 0.9, 4.0);
        let players = [
            Vec3::new(9.0, 0.9, 0.0),
            target,
            Vec3::new(0.0, 0.9, 12.0),
            Vec3::new(3.0, 0.9, 0.0),
            Vec3::new(-6.0, 0.9, 0.0),
        ];
        assert_eq!(
            marked_players(None, 10.0, monster, target, &players),
            vec![target],
            "one mark without spots"
        );
        assert_eq!(
            marked_players(Some(&cave_in_spots()), 10.0, monster, target, &players),
            vec![target, players[3], players[4]],
            "the target first, then the nearest in range, three in all"
        );
    }

    #[test]
    fn extra_spots_lie_on_the_line_through_each_mark_beyond_and_before_it() {
        let spots = special_spots(
            Some(&cave_in_spots()),
            Vec3::ZERO,
            &[Vec3::new(0.0, 0.0, 5.0), Vec3::new(4.0, 0.2, 0.0)],
        );
        let expected = [
            Vec3::new(0.0, 0.0, 5.0),
            Vec3::new(0.0, 0.0, 7.2),
            Vec3::new(0.0, 0.0, 2.8),
            Vec3::new(4.0, 0.2, 0.0),
            Vec3::new(6.2, 0.2, 0.0),
            Vec3::new(1.8, 0.2, 0.0),
        ];
        assert_eq!(spots.len(), expected.len());
        for (spot, want) in spots.iter().zip(expected) {
            assert!(spot.distance(want) < 1e-5, "{spot} vs {want}");
        }
        assert_eq!(
            special_spots(None, Vec3::ZERO, &expected[..1]),
            expected[..1]
        );
    }

    #[test]
    fn every_marked_player_can_step_out_of_every_spot_within_a_few_steps() {
        // The rule "never more than can be dodged": whatever the players' places, a marked player
        // leaves all spots within 2 m (the Cave-In's 1.1 m circles; a player walks about 9 m in its
        // 2 s telegraph).
        let radius = 1.1;
        let layouts: [&[Vec3]; 5] = [
            &[Vec3::new(0.0, 0.0, 5.0)],
            &[Vec3::new(0.0, 0.0, 5.0), Vec3::new(1.5, 0.0, 5.0)],
            &[
                Vec3::new(-1.5, 0.0, 5.0),
                Vec3::new(0.0, 0.0, 5.0),
                Vec3::new(1.5, 0.0, 5.0),
            ],
            &[
                Vec3::new(0.0, 0.0, 4.0),
                Vec3::new(0.0, 0.0, 6.0),
                Vec3::new(0.0, 0.0, 8.0),
            ],
            &[
                Vec3::new(3.0, 0.0, 3.0),
                Vec3::new(-3.0, 0.0, 3.0),
                Vec3::new(0.0, 0.0, 6.0),
            ],
        ];
        for marks in layouts {
            let spots = special_spots(Some(&cave_in_spots()), Vec3::ZERO, marks);
            for mark in marks {
                let escape = escape_distance(&spots, radius, *mark);
                assert!(escape <= 2.0, "{escape} m from {mark} in {marks:?}");
            }
        }
        // A lone mark: a step just past the circle to its side.
        let lone = special_spots(Some(&cave_in_spots()), Vec3::ZERO, &[Vec3::Z * 5.0]);
        assert!(escape_distance(&lone, radius, Vec3::Z * 5.0) <= radius + 0.06);
    }

    #[test]
    fn rocks_fall_from_the_rockfall_start_and_touch_the_ground_at_the_hit() {
        let rockfall = MonsterRockfall {
            from_seconds: 1.3,
            height: 4.0,
            rocks: 4,
            size: 0.3,
            color: [0.4, 0.4, 0.4],
        };
        assert!(
            falling_rocks(&rockfall, 1.1, 1.2, 2.0).is_empty(),
            "not yet"
        );
        assert!(
            falling_rocks(&rockfall, 1.1, 2.0, 2.0).is_empty(),
            "landed: gone"
        );
        let high = falling_rocks(&rockfall, 1.1, 1.3, 2.0);
        let low = falling_rocks(&rockfall, 1.1, 1.999, 2.0);
        assert_eq!(high.len(), 4);
        for (start, end) in high.iter().zip(&low) {
            assert!(start.offset.y >= 4.0, "{start:?}");
            let bottom = end.offset.y - end.size / 2.0;
            assert!(
                bottom < 0.05,
                "near the ground just before the hit: {end:?}"
            );
            let out = Vec2::new(end.offset.x, end.offset.z).length();
            assert!(out + end.size <= 1.1, "inside the circle: {end:?}");
        }
        // The fall quickens: it drops more in its second half.
        let mid = falling_rocks(&rockfall, 1.1, 1.65, 2.0);
        assert!(high[0].offset.y - mid[0].offset.y < mid[0].offset.y - low[0].offset.y);
    }

    #[test]
    fn the_telegraph_has_its_parts_on_every_spot_and_rocks_only_while_they_fall() {
        let special = MonsterSpecial {
            damage: 10,
            min_range: 3.0,
            max_range: 10.0,
            hit_seconds: 2.0,
            recover_seconds: 1.3,
            cooldown_seconds: [8.0, 14.0],
            radius: 1.1,
            telegraph: MonsterMarkTelegraph {
                rockfall: Some(MonsterRockfall {
                    from_seconds: 1.3,
                    height: 4.0,
                    rocks: 3,
                    size: 0.3,
                    color: [0.4, 0.4, 0.4],
                }),
                ..telegraph()
            },
            relocate: None,
            spots: Some(cave_in_spots()),
        };
        let spots = [Vec3::ZERO, Vec3::X * 3.0];
        let count = |parts: &[MarkPart], what: fn(&PartVisual) -> bool| {
            parts.iter().filter(|part| what(&part.visual)).count()
        };
        let early = mark_parts(&special, &spots, 0.5);
        assert_eq!(count(&early, |v| matches!(v, PartVisual::Circle(_))), 2);
        assert_eq!(count(&early, |v| matches!(v, PartVisual::Rim(_))), 2);
        assert_eq!(
            count(&early, |v| matches!(v, PartVisual::Crack(_))),
            2 * 6 * 3
        );
        assert_eq!(count(&early, |v| matches!(v, PartVisual::Rock(_))), 0);
        let falling = mark_parts(&special, &spots, 1.5);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Rock(_))), 6);
    }
}
