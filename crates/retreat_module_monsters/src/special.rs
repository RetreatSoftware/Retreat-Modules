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
//!   nears ([`mark_cracks`]), from the start to the hit; with a [`MonsterRockfall`] boulders fall
//!   onto every spot from `from_seconds` and land at the hit ([`falling_rocks`]), a dust burst and
//!   debris come off every spot at the hit ([`impact_dust`], [`impact_debris`]), and the boulders
//!   lie a moment, then go. The spots are remembered after the shared marks go at the hit, so the
//!   impact is drawn where they fell.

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
/// How far from a spot's middle the boulders land, as a share of its radius (inside the circle).
const ROCK_SPREAD: f32 = 0.45;
/// A boulder's block proportions (width, height, depth as shares of its size) and its tilt
/// (radians), so it reads as a chunk of rock and not a die; the second, smaller block fused to it
/// (share of the size, where it sits as shares of the size, its own turn).
const BOULDER_SHAPE: Vec3 = Vec3::new(1.0, 0.72, 0.86);
const BOULDER_TILT: f32 = 0.32;
const BOULDER_CHIP_SHARE: f32 = 0.62;
const BOULDER_CHIP_OFFSET: Vec3 = Vec3::new(0.28, 0.2, -0.18);
const BOULDER_CHIP_TURN: f32 = 0.8;
/// How far the dust burst grows (shares of the spot's radius: at the hit and at its end) and how
/// high its puff stands above the ground at the hit (share of the boulder size).
const DUST_START_SHARE: f32 = 0.7;
const DUST_END_SHARE: f32 = 1.6;
/// Debris per spot thrown off at the hit: its size (share of the boulder size), how far out it
/// flies (share of the spot's radius) and how high its arc goes (metres).
const DEBRIS_PER_SPOT: u32 = 6;
const DEBRIS_SIZE_SHARE: f32 = 0.16;
const DEBRIS_REACH_SHARE: f32 = 1.5;
const DEBRIS_ARC: f32 = 0.7;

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

/// Marks a boulder of a special's telegraph, falling or lying (`assert.monster_rocks` counts them;
/// a boulder's fused second block carries no mark).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterRock;

/// Marks the impact dust burst of one spot (`assert.monster_dust` counts them).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterDust;

/// One straight piece of a crack: its middle (relative to the mark, on the ground plane), its
/// direction as a yaw about the up axis (0 runs along +Z) and its length.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct CrackPiece {
    pub middle: Vec3,
    pub yaw: f32,
    pub length: f32,
}

/// One block of a boulder or one piece of debris: where its middle is (relative to the spot's
/// ground), how it is turned, its box size and whether it is a boulder's main block (counted by
/// `assert.monster_rocks`) or a fused block or debris.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct RockPiece {
    pub offset: Vec3,
    pub rotation: Quat,
    pub size: Vec3,
    pub main: bool,
}

/// The impact dust of one spot: a disc on the ground of `radius` at `opacity`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct DustPuff {
    pub radius: f32,
    pub opacity: f32,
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

/// The boulders of one spot of `radius`, `seconds` after the special's start: none before the
/// rockfall's `from_seconds`; until the hit `rocks` boulders spread inside the circle (a sunflower
/// spiral), each falling from `height` with a quickening fall (the height left is
/// `height * (1 - share^2)`, a little staggered), its bottom touching the ground at the hit; then
/// lying on the ground for `rest_seconds`; then none. Each boulder is two blocks: a main block of
/// `size` (tilted, [`BOULDER_SHAPE`]) and a smaller one fused to it. Pure.
pub fn falling_rocks(
    rockfall: &MonsterRockfall,
    radius: f32,
    seconds: f32,
    hit_seconds: f32,
) -> Vec<RockPiece> {
    if seconds < rockfall.from_seconds || seconds >= hit_seconds + rockfall.rest_seconds {
        return Vec::new();
    }
    let share =
        ((seconds - rockfall.from_seconds) / (hit_seconds - rockfall.from_seconds)).min(1.0);
    let drop = rockfall.height * (1.0 - share * share);
    let golden = std::f32::consts::PI * (3.0 - 5.0_f32.sqrt());
    let mut pieces = Vec::new();
    for index in 0..rockfall.rocks {
        let along = ((index as f32 + 0.5) / rockfall.rocks as f32).sqrt();
        let angle = golden * index as f32 + 0.6;
        let out = radius * ROCK_SPREAD * along;
        // Boulders differ a little in size and start a little apart in height.
        let size = rockfall.size * (0.8 + 0.4 * ((index * 7) % 5) as f32 / 4.0);
        let stagger = rockfall.height * 0.15 * ((index * 3) % 4) as f32 / 3.0 * (1.0 - share);
        let block = BOULDER_SHAPE * size;
        let rotation = Quat::from_rotation_y(angle * 1.7)
            * Quat::from_rotation_x(BOULDER_TILT * if index % 2 == 0 { 1.0 } else { -1.0 })
            * Quat::from_rotation_z(BOULDER_TILT * 0.6);
        // The bottom of the tilted block touches the ground at the hit.
        let lowest = block_half_height(block, rotation);
        let middle = Vec3::new(
            ops::sin(angle) * out,
            drop + stagger + lowest,
            ops::cos(angle) * out,
        );
        pieces.push(RockPiece {
            offset: middle,
            rotation,
            size: block,
            main: true,
        });
        let chip = Vec3::splat(BOULDER_CHIP_SHARE * size) * BOULDER_SHAPE.zxy();
        let chip_rotation = rotation * Quat::from_rotation_y(BOULDER_CHIP_TURN);
        let chip_middle = middle + rotation * (BOULDER_CHIP_OFFSET * size);
        // Never below the ground once landed.
        let chip_floor = block_half_height(chip, chip_rotation);
        pieces.push(RockPiece {
            offset: Vec3::new(
                chip_middle.x,
                chip_middle.y.max(chip_floor + drop),
                chip_middle.z,
            ),
            rotation: chip_rotation,
            size: chip,
            main: false,
        });
    }
    pieces
}

/// Half the vertical extent of a box of `size` turned by `rotation` (how high its middle must
/// stand for its lowest corner to touch the ground). Pure.
fn block_half_height(size: Vec3, rotation: Quat) -> f32 {
    let half = size / 2.0;
    [rotation * Vec3::X, rotation * Vec3::Y, rotation * Vec3::Z]
        .iter()
        .zip([half.x, half.y, half.z])
        .map(|(axis, extent)| axis.y.abs() * extent)
        .sum()
}

/// The dust burst of one spot of `radius`, `seconds` after the special's start: from the hit for
/// `dust_seconds`, a disc growing from [`DUST_START_SHARE`] to [`DUST_END_SHARE`] of the radius
/// (fast first) while its opacity fades from `dust_opacity` to nothing; `None` outside. Pure.
pub fn impact_dust(
    rockfall: &MonsterRockfall,
    radius: f32,
    seconds: f32,
    hit_seconds: f32,
) -> Option<DustPuff> {
    let since = seconds - hit_seconds;
    if since < 0.0 || since >= rockfall.dust_seconds {
        return None;
    }
    let share = since / rockfall.dust_seconds;
    let grow = 1.0 - (1.0 - share) * (1.0 - share);
    Some(DustPuff {
        radius: radius * (DUST_START_SHARE + (DUST_END_SHARE - DUST_START_SHARE) * grow),
        opacity: rockfall.dust_opacity * (1.0 - share),
    })
}

/// The debris of one spot of `radius`, `seconds` after the special's start: from the hit for
/// `dust_seconds`, [`DEBRIS_PER_SPOT`] small chunks thrown out from the middle in even directions,
/// out to [`DEBRIS_REACH_SHARE`] of the radius along a [`DEBRIS_ARC`]-high arc, back on the ground
/// at the end; none outside. Pure.
pub fn impact_debris(
    rockfall: &MonsterRockfall,
    radius: f32,
    seconds: f32,
    hit_seconds: f32,
) -> Vec<RockPiece> {
    let since = seconds - hit_seconds;
    if since < 0.0 || since >= rockfall.dust_seconds {
        return Vec::new();
    }
    let share = since / rockfall.dust_seconds;
    let size = rockfall.size * DEBRIS_SIZE_SHARE;
    (0..DEBRIS_PER_SPOT)
        .map(|index| {
            let angle = std::f32::consts::TAU * index as f32 / DEBRIS_PER_SPOT as f32 + 0.3;
            let out = radius * (0.3 + (DEBRIS_REACH_SHARE - 0.3) * share);
            let up = DEBRIS_ARC * 4.0 * share * (1.0 - share);
            RockPiece {
                offset: Vec3::new(
                    ops::sin(angle) * out,
                    up + size / 2.0,
                    ops::cos(angle) * out,
                ),
                rotation: Quat::from_rotation_y(angle) * Quat::from_rotation_x(share * 6.0),
                size: Vec3::splat(size),
                main: false,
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
    /// A boulder's fused block or a piece of debris (not counted).
    Chip(BoxVisual),
    Dust(DiscVisual),
}

/// The parts of one monster's mark telegraph (local, render only), in [`mark_parts`]' order, and
/// the part names they were spawned with (a changed list is spawned again).
#[derive(Debug, Clone, Default)]
pub(crate) struct MarkParts {
    entities: Vec<Entity>,
    names: Vec<String>,
    /// The spots they were drawn on, kept to draw the impact after the shared marks go.
    spots: Vec<Vec3>,
}

fn rgb(color: [f32; 3]) -> Color {
    Color::srgb(color[0], color[1], color[2])
}

/// Seconds since the special began on this machine, from the animator (`None` without one or once
/// its special's clips are over).
fn special_seconds(animator: Option<&MonsterAnimator>) -> Option<f32> {
    animator.and_then(|animator| animator.special_seconds)
}

/// Every part of a special's telegraph at `seconds` after its start: per spot, before the hit, its
/// circle, rim and crack pieces; with a rockfall its boulders (falling, then lying), and from the hit
/// its dust burst and debris. Pure.
fn mark_parts(special: &MonsterSpecial, spots: &[Vec3], seconds: f32) -> Vec<MarkPart> {
    let telegraph = special.telegraph;
    let color = rgb(telegraph.color);
    let progress = (seconds / special.hit_seconds).clamp(0.0, 1.0);
    let cracks = mark_cracks(&telegraph, special.radius, progress);
    let before_hit = seconds < special.hit_seconds;
    let rocks = telegraph.rockfall.map_or(Vec::new(), |rockfall| {
        let mut rocks = falling_rocks(&rockfall, special.radius, seconds, special.hit_seconds);
        rocks.extend(impact_debris(
            &rockfall,
            special.radius,
            seconds,
            special.hit_seconds,
        ));
        rocks
    });
    let dust = telegraph
        .rockfall
        .and_then(|rockfall| impact_dust(&rockfall, special.radius, seconds, special.hit_seconds));
    let mut parts = Vec::new();
    for (index, spot) in spots.iter().enumerate() {
        let ground = Transform::from_translation(*spot + Vec3::Y * MARK_LIFT);
        if let (Some(rockfall), Some(dust)) = (telegraph.rockfall, dust) {
            parts.push(MarkPart {
                name: format!("mark_{index}_dust"),
                transform: ground,
                visual: PartVisual::Dust(DiscVisual {
                    radius: dust.radius,
                    inner_radius: 0.0,
                    color: rgb(rockfall.dust_color),
                    opacity: dust.opacity,
                }),
            });
        }
        if let Some(rockfall) = telegraph.rockfall {
            for (rock, piece) in rocks.iter().enumerate() {
                let visual = BoxVisual {
                    size: piece.size,
                    color: rgb(rockfall.color),
                    glow: 0.0,
                };
                parts.push(MarkPart {
                    name: format!("mark_{index}_rock_{rock}"),
                    transform: Transform::from_translation(*spot + piece.offset)
                        .with_rotation(piece.rotation),
                    visual: if piece.main {
                        PartVisual::Rock(visual)
                    } else {
                        PartVisual::Chip(visual)
                    },
                });
            }
        }
        if !before_hit {
            continue;
        }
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
    }
    parts
}

/// Draws each special's telegraph on every spot from its start to its hit, and a rockfall's
/// impact until it is over (from the spots kept here: the shared marks go at the hit), then takes
/// it away (every machine).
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
        let alive = health.is_none_or(|health| health.is_alive());
        let seconds = special_seconds(animator);
        let spots = match mark {
            Some(MonsterMark(marks)) if monster.mode == Mode::Special && alive => {
                let feet = kind.body(*players).feet(transform.translation);
                special_spots(special.spots.as_ref(), feet, marks)
            }
            // The marks went at the hit: the rockfall's impact plays on where it fell, by this
            // machine's own special clock (which may also still be a little before the hit).
            _ => {
                let lasting = special.telegraph.rockfall.is_some_and(|rockfall| {
                    seconds.is_some_and(|seconds| {
                        seconds < special.hit_seconds + rockfall.after_hit_seconds()
                    })
                });
                match shown.get(&entity) {
                    Some(kept) if lasting && alive => kept.spots.clone(),
                    _ => continue,
                }
            }
        };
        let parts = mark_parts(&special, &spots, seconds.unwrap_or(0.0));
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
                            PartVisual::Chip(visual) => {
                                spawned.insert(*visual);
                            }
                            PartVisual::Dust(disc) => {
                                spawned.insert((*disc, MonsterDust));
                            }
                        }
                        spawned.id()
                    })
                    .collect()
            }
        };
        for (part, wanted_part) in entities.iter().zip(&parts) {
            match &wanted_part.visual {
                PartVisual::Circle(disc) | PartVisual::Rim(disc) | PartVisual::Dust(disc) => {
                    if let Ok((mut at, mut visual)) = discs.get_mut(*part) {
                        if *at != wanted_part.transform {
                            *at = wanted_part.transform;
                        }
                        if *visual != *disc {
                            *visual = *disc;
                        }
                    }
                }
                PartVisual::Crack(wanted_box)
                | PartVisual::Rock(wanted_box)
                | PartVisual::Chip(wanted_box) => {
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
        wanted.insert(
            entity,
            MarkParts {
                entities,
                names,
                spots,
            },
        );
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

    fn rockfall() -> MonsterRockfall {
        MonsterRockfall {
            from_seconds: 1.65,
            height: 6.0,
            rocks: 2,
            size: 0.9,
            color: [0.4, 0.4, 0.4],
            rest_seconds: 0.4,
            dust_seconds: 0.5,
            dust_color: [0.5, 0.45, 0.4],
            dust_opacity: 0.6,
        }
    }

    fn mains(pieces: &[RockPiece]) -> Vec<RockPiece> {
        pieces.iter().copied().filter(|piece| piece.main).collect()
    }

    /// The lowest point of a turned box, relative to the spot's ground.
    fn bottom(piece: &RockPiece) -> f32 {
        piece.offset.y - block_half_height(piece.size, piece.rotation)
    }

    #[test]
    fn boulders_fall_from_out_of_view_land_at_the_hit_lie_a_moment_then_go() {
        let rockfall = rockfall();
        assert!(
            falling_rocks(&rockfall, 1.1, 1.6, 2.0).is_empty(),
            "not yet"
        );
        let high = mains(&falling_rocks(&rockfall, 1.1, 1.65, 2.0));
        let mid = mains(&falling_rocks(&rockfall, 1.1, 1.825, 2.0));
        let low = mains(&falling_rocks(&rockfall, 1.1, 1.999, 2.0));
        let landed = mains(&falling_rocks(&rockfall, 1.1, 2.0, 2.0));
        let resting = mains(&falling_rocks(&rockfall, 1.1, 2.39, 2.0));
        assert_eq!(high.len(), 2, "two boulders a spot");
        assert!(
            falling_rocks(&rockfall, 1.1, 2.4, 2.0).is_empty(),
            "gone after the rest"
        );
        for index in 0..2 {
            assert!(
                bottom(&high[index]) >= 6.0 - 1e-3,
                "out of view first: {:?}",
                high[index]
            );
            assert!(
                bottom(&low[index]) < 0.05,
                "near the ground just before the hit"
            );
            assert!(
                bottom(&landed[index]).abs() < 1e-3,
                "on the ground at the hit"
            );
            assert_eq!(landed[index], resting[index], "lying still");
            // Boulder-sized: most of a metre, half the circle's width or so.
            let across = landed[index].size.x.max(landed[index].size.z);
            assert!((0.6..=1.2).contains(&across), "{across}");
            let out = Vec2::new(landed[index].offset.x, landed[index].offset.z).length();
            assert!(
                out + across / 2.0 <= 1.1 + 0.15,
                "on the spot: {:?}",
                landed[index]
            );
        }
        // The fall quickens: it drops more in its second half.
        assert!(high[0].offset.y - mid[0].offset.y < mid[0].offset.y - low[0].offset.y);
        // Each boulder is two fused blocks, never below the ground once landed.
        let all = falling_rocks(&rockfall, 1.1, 2.0, 2.0);
        assert_eq!(all.len(), 4);
        for piece in &all {
            assert!(bottom(piece) > -1e-3, "{piece:?}");
        }
    }

    #[test]
    fn the_impact_dust_grows_and_fades_and_the_debris_flies_out_and_lands() {
        let rockfall = rockfall();
        assert_eq!(impact_dust(&rockfall, 1.1, 1.99, 2.0), None);
        assert!(impact_debris(&rockfall, 1.1, 1.99, 2.0).is_empty());
        let start = impact_dust(&rockfall, 1.1, 2.0, 2.0).expect("at the hit");
        let later = impact_dust(&rockfall, 1.1, 2.4, 2.0).expect("still");
        assert!((start.opacity - 0.6).abs() < 1e-5);
        assert!(later.radius > start.radius && later.opacity < start.opacity);
        assert!(later.radius > 1.1, "beyond the circle");
        assert_eq!(impact_dust(&rockfall, 1.1, 2.5, 2.0), None, "over");
        let rising = impact_debris(&rockfall, 1.1, 2.25, 2.0);
        assert_eq!(rising.len(), DEBRIS_PER_SPOT as usize);
        assert!(
            rising
                .iter()
                .all(|piece| !piece.main && piece.offset.y > 0.5)
        );
        assert!(impact_debris(&rockfall, 1.1, 2.5, 2.0).is_empty());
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
                rockfall: Some(rockfall()),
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
        let falling = mark_parts(&special, &spots, 1.8);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Rock(_))), 4);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Chip(_))), 4);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Dust(_))), 0);
        // At the impact: no circle any more, the boulders down, dust and debris on every spot.
        let impact = mark_parts(&special, &spots, 2.1);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Circle(_))), 0);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Crack(_))), 0);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Rock(_))), 4);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Dust(_))), 2);
        assert_eq!(
            count(&impact, |v| matches!(v, PartVisual::Chip(_))),
            4 + 2 * DEBRIS_PER_SPOT as usize
        );
        assert!(
            mark_parts(&special, &spots, 2.5).is_empty(),
            "cleared quickly"
        );
    }
}
