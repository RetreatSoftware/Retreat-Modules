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
    BoxVisual, CrystalVisual, DiscVisual, GroundRectVisual, Intangible, NetState, PhysicsTeleport,
    RetiredEntity,
};
use retreat_gameplay_api::{CharacterSize, Health, ticks_from_seconds};
use serde::{Deserialize, Serialize};

use crate::animate::MonsterAnimator;
use crate::brain::{Brain, Mode};
use crate::{
    Monster, MonsterCrystals, MonsterMarkTelegraph, MonsterRockfall, MonsterShockwave,
    MonsterSpecial, MonsterSpecialAim, MonsterSpecialArea, MonsterSpecialSpots, MonstersConfig,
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
/// How far a ring crystal leans out from upright at most (radians); each leans 60 to 120% of it.
const CRYSTAL_LEAN: f32 = 0.42;
/// The middle crystal's small lean (radians): a perfectly upright shard looks placed, not grown.
const CRYSTAL_MIDDLE_LEAN: f32 = 0.1;
/// A box area's impact: the box flashes this much more solid at the hit and fades over these
/// seconds (the slam landing).
const BOX_FLASH_SECONDS: f32 = 0.35;
const BOX_FLASH_OPACITY_FACTOR: f32 = 2.5;
/// How much more solid a box's growing fill is than the box.
const BOX_GROWING_OPACITY_FACTOR: f32 = 1.6;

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

/// Marks a crystal rising out of a spot (`assert.monster_crystals` counts them).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterCrystal;

/// Marks a shockwave's ring (`assert.monster_shockwave`).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct MonsterShockwaveRing;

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

/// The marks a special locks at its start where the monster's feet are `feet`, pure: with aim
/// `Feet` the target's feet and the nearest other players' (`players_feet`, [`marked_players`]);
/// `Ahead` one spot `distance` ahead of `feet` towards the target (along +Z if it stands on the
/// monster's spot); `Itself` its own feet.
pub fn special_marks(
    special: &MonsterSpecial,
    feet: Vec3,
    target_feet: Vec3,
    players_feet: &[Vec3],
) -> Vec<Vec3> {
    match special.aim {
        MonsterSpecialAim::Feet => marked_players(
            special.spots.as_ref(),
            special.max_range,
            feet,
            target_feet,
            players_feet,
        ),
        MonsterSpecialAim::Ahead { distance } => {
            let line = (flat(target_feet) - flat(feet))
                .try_normalize()
                .unwrap_or(Vec2::Y);
            vec![feet + Vec3::new(line.x, 0.0, line.y) * distance]
        }
        MonsterSpecialAim::Itself => vec![feet],
    }
}

/// Every spot of a special in the order they are hit, pure: [`special_spots`], nearest the
/// monster's `feet` first when the special staggers its spots (a stable order otherwise kept).
pub fn spots_in_order(special: &MonsterSpecial, feet: Vec3, marks: &[Vec3]) -> Vec<Vec3> {
    let mut spots = special_spots(special.spots.as_ref(), feet, marks);
    if special.stagger_seconds > 0.0 {
        spots.sort_by(|a, b| {
            flat(*a)
                .distance(flat(feet))
                .total_cmp(&flat(*b).distance(flat(feet)))
        });
    }
    spots
}

/// Seconds from a special's start to the hit of its `index`-th spot (in [`spots_in_order`]). Pure.
pub fn spot_hit_seconds(special: &MonsterSpecial, index: usize) -> f32 {
    special.hit_seconds + special.stagger_seconds * index as f32
}

/// Whether `point` lies inside the box of a special's `Box` area on the ground plane: centred on
/// `spot`, `length` along the line from `feet` through `spot`, `width` across. Pure.
pub fn in_special_box(feet: Vec3, spot: Vec3, length: f32, width: f32, point: Vec3) -> bool {
    let along = (flat(spot) - flat(feet)).try_normalize().unwrap_or(Vec2::Y);
    let across = Vec2::new(-along.y, along.x);
    let offset = flat(point) - flat(spot);
    offset.dot(along).abs() <= length / 2.0 && offset.dot(across).abs() <= width / 2.0
}

/// The yaw (about the up axis, 0 along +Z) of a special box's length: from `feet` towards `spot`.
/// Pure.
pub fn special_box_yaw(feet: Vec3, spot: Vec3) -> f32 {
    let along = (flat(spot) - flat(feet)).try_normalize().unwrap_or(Vec2::Y);
    ops::atan2(along.x, along.y)
}

/// Where a shockwave's front is `since_hit` seconds after its hit, pure: `speed * since_hit`
/// metres from its spot, `None` before the hit and once it has passed `radius`.
pub fn shockwave_front(wave: &MonsterShockwave, radius: f32, since_hit: f32) -> Option<f32> {
    if since_hit < 0.0 {
        return None;
    }
    let front = wave.speed * since_hit;
    (front <= radius + 1e-4).then_some(front.min(radius))
}

/// Whether a shockwave whose front is `front` metres from its spot `centre` (its ground) hurts a
/// body whose feet are at `feet` now, pure: the feet lie in the band from `front - width` to
/// `front` on the ground plane and are at most `clear_height` above the spot's ground (higher:
/// it jumped over the wave). Walls are the caller's.
pub fn shockwave_reaches(wave: &MonsterShockwave, centre: Vec3, front: f32, feet: Vec3) -> bool {
    let distance = flat(feet).distance(flat(centre));
    let in_band = distance <= front && distance >= front - wave.width;
    in_band && feet.y - centre.y <= wave.clear_height
}

/// The crystals of one spot `since_hit` seconds after that spot's hit, pure: none before it or
/// after `rise_seconds + rest_seconds`; a cluster of `count` pointed shards (drawn as
/// `CrystalVisual`): the first the tallest, nearly upright in the middle, the others shorter in a
/// tight ring around it (a quarter of `radius` out, alternating nearer and farther), each leaning
/// outward by its own angle and turned its own way, so the cluster reads as grown crystal, not a
/// wall. They rise from below the ground with a fast start (`1 - (1 - share)^2`) to full height at
/// `rise_seconds`, then stand. Each piece's offset is its middle relative to the spot's ground;
/// `main` marks every shard.
pub fn rising_crystals(crystals: &MonsterCrystals, radius: f32, since_hit: f32) -> Vec<RockPiece> {
    if since_hit < 0.0 || since_hit >= crystals.after_hit_seconds() {
        return Vec::new();
    }
    let share = (since_hit / crystals.rise_seconds).min(1.0);
    let grown = 1.0 - (1.0 - share) * (1.0 - share);
    (0..crystals.count)
        .map(|index| {
            let (out, lean, size) = if index == 0 {
                (0.0, CRYSTAL_MIDDLE_LEAN, 1.0)
            } else {
                let reach = radius * (0.2 + 0.08 * (index % 2) as f32);
                let lean = CRYSTAL_LEAN * (0.6 + 0.3 * (index % 3) as f32);
                (reach, lean, 0.45 + 0.17 * (index % 3) as f32)
            };
            let angle = std::f32::consts::TAU * index.saturating_sub(1) as f32
                / crystals.count.saturating_sub(1).max(1) as f32
                + 0.4;
            let height = crystals.height * size;
            let width = crystals.width * (0.6 + 0.4 * size);
            let outward = Vec3::new(ops::sin(angle), 0.0, ops::cos(angle));
            // Lean outward, then spin the shard about its own axis so no two show the same facet.
            let rotation = Quat::from_rotation_y(angle)
                * Quat::from_rotation_x(lean)
                * Quat::from_rotation_y(1.1 * index as f32);
            // The shard's middle: half its height up its own axis from its base, which rises from
            // a full height under the ground.
            let base = outward * out + Vec3::Y * (-height * (1.0 - grown));
            let axis = rotation * Vec3::Y;
            RockPiece {
                offset: base + axis * (height / 2.0),
                rotation,
                size: Vec3::new(width, height, width),
                main: true,
            }
        })
        .collect()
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

/// What the special does this tick where the game is decided (after `think` wrote the brain and
/// the mode): before its hit the marks are shared and a relocation runs; from the hit on, every
/// spot's damage lands in its own tick (`spot_hit_seconds`; a box at the hit, a shockwave every
/// tick its front travels), each combatant hurt at most once per special; after its last damage
/// (or when it stops being in its special) the marks go. `body` is the monster's size, `mode` its
/// mode after this tick's decision.
pub(crate) fn special_tick(
    world: &mut World,
    entity: Entity,
    special: &MonsterSpecial,
    body: CharacterSize,
    mode: Mode,
    timestep: Duration,
) {
    let Some(brain) = world.get::<Brain>(entity).cloned() else {
        return;
    };
    if brain.marks.is_empty() {
        return;
    }
    let age = brain.windup_age;
    let ticks = |seconds: f32| ticks_from_seconds(seconds, timestep);
    let shared = MonsterMark(brain.marks.clone());
    if world.get::<MonsterMark>(entity) != Some(&shared) {
        world.entity_mut(entity).insert(shared);
    }
    if mode == Mode::Special {
        if let Some(relocate) = special.relocate {
            let mark = brain.marks[0];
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
    let hit_ticks = ticks(special.hit_seconds);
    if age == hit_ticks && special.relocate.is_some() {
        world.entity_mut(entity).remove::<Intangible>();
    }
    let feet = world
        .get::<Transform>(entity)
        .map_or(Vec3::ZERO, |transform| body.feet(transform.translation));
    let damage = crate::scaled(
        special.damage,
        world
            .get::<crate::life::Strength>(entity)
            .map_or(1.0, |strength| strength.0),
    );
    let middle_of = |spot: Vec3| spot + Vec3::Y * (body.height / 2.0);
    let mut struck = brain.special_struck.clone();
    let mut released = false;
    match special.area {
        MonsterSpecialArea::Circles => {
            let spots = spots_in_order(special, feet, &brain.marks);
            let due: Vec<(Vec3, Vec3)> = spots
                .iter()
                .enumerate()
                .filter(|(index, _)| age == ticks(spot_hit_seconds(special, *index)))
                .map(|(_, spot)| (middle_of(*spot), *spot))
                .collect();
            if !due.is_empty() {
                released = true;
                let radius = special.radius;
                let hit = crate::burst::area_hits_where(world, entity, damage, &struck, |at| {
                    due.iter()
                        .filter(|(_, spot)| crate::burst::in_burst(*spot, radius, at))
                        .map(|(middle, _)| *middle)
                        .collect()
                });
                struck.extend(hit);
            }
        }
        MonsterSpecialArea::Box { length, width } => {
            if age == hit_ticks {
                released = true;
                let spot = brain.marks[0];
                let from = middle_of(feet);
                let hit = crate::burst::area_hits_where(world, entity, damage, &struck, |at| {
                    in_special_box(feet, spot, length, width, at)
                        .then_some(from)
                        .into_iter()
                        .collect()
                });
                struck.extend(hit);
            }
        }
        MonsterSpecialArea::Shockwave(wave) => {
            // Its releases: the hit (the wave starts) and every tick it reached someone.
            released = age == hit_ticks;
            let since_hit = (age as f32 - hit_ticks as f32) * timestep.as_secs_f32();
            if let Some(front) = shockwave_front(&wave, special.radius, since_hit) {
                let centre = brain.marks[0];
                let from = middle_of(centre);
                let players = *world.resource::<CharacterSize>();
                let hit = crate::burst::area_hits_where(world, entity, damage, &struck, |at| {
                    shockwave_reaches(&wave, centre, front, players.feet(at))
                        .then_some(from)
                        .into_iter()
                        .collect()
                });
                released |= !hit.is_empty();
                struck.extend(hit);
            }
        }
    }
    let over = age >= ticks(special.last_hit_seconds()) || mode != Mode::SpecialRecover;
    if let Some(mut brain) = world.get_mut::<Brain>(entity) {
        if released {
            brain.releases.push(age);
        }
        brain.special_struck = struck;
        if over {
            brain.marks.clear();
        }
    }
    if over {
        world.entity_mut(entity).remove::<MonsterMark>();
    }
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
    /// A box area's fill (counted like a circle: the area of its one spot).
    Area(GroundRectVisual),
    /// A box area's rim strip or growing fill (not counted).
    Strip(GroundRectVisual),
    Crystal(CrystalVisual),
    Ring(DiscVisual),
}

/// The parts of one monster's mark telegraph (local, render only), in [`mark_parts`]' order, and
/// the part names they were spawned with (a changed list is spawned again).
#[derive(Debug, Clone, Default)]
pub(crate) struct MarkParts {
    entities: Vec<Entity>,
    names: Vec<String>,
    /// The spots they were drawn on (in hit order) and the monster's feet, kept to draw what
    /// follows a hit after the shared marks go.
    spots: Vec<Vec3>,
    feet: Vec3,
    /// Which special and which use of it (`Monster::special`, the special count at its start).
    special: (u32, u32),
    /// Seconds since that special began on this machine: the animator's special clock while it
    /// runs, then counted on by frame time (the effects may outlast the clips).
    seconds: f32,
    /// Whether an animator's clock ever timed it. Without one (no model: tests, placeholders)
    /// nothing is drawn after the shared marks go, since nothing says how far the effects are.
    clocked: bool,
}

fn rgb(color: [f32; 3]) -> Color {
    Color::srgb(color[0], color[1], color[2])
}

/// Seconds since the special began on this machine, from the animator (`None` without one or once
/// its special's clips are over).
fn special_seconds(animator: Option<&MonsterAnimator>) -> Option<f32> {
    animator.and_then(|animator| animator.special_seconds)
}

/// Seconds from a special's start until nothing of it is drawn any more with `spots` spots: the
/// last spot's hit plus what follows a hit (boulders and dust, crystals, a box's flash, the
/// shockwave's travel). Pure.
pub fn special_drawn_until(special: &MonsterSpecial, spots: usize) -> f32 {
    let last_hit = spot_hit_seconds(special, spots.saturating_sub(1));
    let telegraph = &special.telegraph;
    let after = [
        telegraph
            .rockfall
            .map_or(0.0, |rockfall| rockfall.after_hit_seconds()),
        telegraph
            .crystals
            .map_or(0.0, |crystals| crystals.after_hit_seconds()),
        match special.area {
            MonsterSpecialArea::Box { .. } => BOX_FLASH_SECONDS,
            MonsterSpecialArea::Shockwave(wave) => wave.travel_seconds(special.radius),
            MonsterSpecialArea::Circles => 0.0,
        },
    ]
    .into_iter()
    .fold(0.0_f32, f32::max);
    last_hit + after
}

/// The circle, rim and cracks of a round area of `radius` at `ground` (`progress` 0 at the start,
/// 1 at its hit), named `mark_<index>_*`.
fn circle_parts(
    telegraph: &MonsterMarkTelegraph,
    index: usize,
    spot: Vec3,
    radius: f32,
    progress: f32,
) -> Vec<MarkPart> {
    let color = rgb(telegraph.color);
    let ground = Transform::from_translation(spot + Vec3::Y * MARK_LIFT);
    let mut parts = vec![
        MarkPart {
            name: format!("mark_{index}_circle"),
            transform: ground,
            visual: PartVisual::Circle(DiscVisual {
                radius,
                inner_radius: 0.0,
                color,
                opacity: telegraph.opacity,
            }),
        },
        MarkPart {
            name: format!("mark_{index}_rim"),
            transform: ground,
            visual: PartVisual::Rim(DiscVisual {
                radius,
                inner_radius: radius - telegraph.rim,
                color,
                opacity: (telegraph.opacity * RIM_OPACITY_FACTOR).min(1.0),
            }),
        },
    ];
    for (crack, piece) in mark_cracks(telegraph, radius, progress).iter().enumerate() {
        parts.push(MarkPart {
            name: format!("mark_{index}_crack_{crack}"),
            transform: Transform::from_translation(spot + Vec3::Y * CRACK_LIFT + piece.middle)
                .with_rotation(Quat::from_rotation_y(piece.yaw)),
            visual: PartVisual::Crack(BoxVisual {
                size: Vec3::new(telegraph.crack_width, CRACK_HEIGHT, piece.length),
                color: rgb(telegraph.crack_color),
                glow: telegraph.crack_glow,
            }),
        });
    }
    parts
}

/// The fill, rim strips and growing fill of a box area of `length` x `width` on `spot`, its length
/// along `yaw` (`progress` 0 at the start, 1 at the hit; after the hit only the fading flash,
/// `flash` 1 at the hit to 0), named `mark_0_*`.
fn box_parts(
    telegraph: &MonsterMarkTelegraph,
    spot: Vec3,
    yaw: f32,
    (length, width): (f32, f32),
    progress: f32,
    flash: Option<f32>,
) -> Vec<MarkPart> {
    let color = rgb(telegraph.color);
    let turn = Quat::from_rotation_y(yaw);
    let at = |offset: Vec3, lift: f32| {
        Transform::from_translation(spot + turn * offset + Vec3::Y * lift).with_rotation(turn)
    };
    let rect = |size: Vec2, opacity: f32| GroundRectVisual {
        size,
        color,
        opacity: opacity.min(1.0),
    };
    if let Some(flash) = flash {
        return vec![MarkPart {
            name: "mark_0_flash".to_string(),
            transform: at(Vec3::ZERO, MARK_LIFT),
            visual: PartVisual::Strip(rect(
                Vec2::new(width, length),
                telegraph.opacity * BOX_FLASH_OPACITY_FACTOR * flash,
            )),
        }];
    }
    let rim = telegraph.rim;
    let solid = telegraph.opacity * RIM_OPACITY_FACTOR;
    let grown = length * progress.clamp(0.0, 1.0);
    let mut parts = vec![
        MarkPart {
            name: "mark_0_area".to_string(),
            transform: at(Vec3::ZERO, MARK_LIFT),
            visual: PartVisual::Area(rect(Vec2::new(width, length), telegraph.opacity)),
        },
        MarkPart {
            name: "mark_0_rim_near".to_string(),
            transform: at(Vec3::Z * -(length - rim) / 2.0, MARK_LIFT + 0.005),
            visual: PartVisual::Strip(rect(Vec2::new(width, rim), solid)),
        },
        MarkPart {
            name: "mark_0_rim_far".to_string(),
            transform: at(Vec3::Z * (length - rim) / 2.0, MARK_LIFT + 0.005),
            visual: PartVisual::Strip(rect(Vec2::new(width, rim), solid)),
        },
        MarkPart {
            name: "mark_0_rim_left".to_string(),
            transform: at(Vec3::X * (width - rim) / 2.0, MARK_LIFT + 0.005),
            visual: PartVisual::Strip(rect(Vec2::new(rim, length), solid)),
        },
        MarkPart {
            name: "mark_0_rim_right".to_string(),
            transform: at(Vec3::X * -(width - rim) / 2.0, MARK_LIFT + 0.005),
            visual: PartVisual::Strip(rect(Vec2::new(rim, length), solid)),
        },
    ];
    if grown > 0.01 {
        // From the near edge (the monster's side) out towards the far edge as the hit nears.
        parts.push(MarkPart {
            name: "mark_0_growing".to_string(),
            transform: at(Vec3::Z * (grown - length) / 2.0, MARK_LIFT + 0.0025),
            visual: PartVisual::Strip(rect(
                Vec2::new(width, grown),
                telegraph.opacity * BOX_GROWING_OPACITY_FACTOR,
            )),
        });
    }
    parts
}

/// Every part of a special's telegraph and what follows its hits at `seconds` after its start,
/// pure: `spots` in hit order ([`spots_in_order`]), `feet` the monster's. Circles: before each
/// spot's own hit its circle, rim and cracks; with a rockfall its boulders, dust and debris; with
/// crystals the prisms rising at its hit. A box: its fill, rim strips and a fill growing from the
/// monster's side until the hit, then a short fading flash. A shockwave: the circle it will reach
/// until the hit, then its ring travelling out.
fn mark_parts(special: &MonsterSpecial, feet: Vec3, spots: &[Vec3], seconds: f32) -> Vec<MarkPart> {
    let telegraph = special.telegraph;
    let mut parts = Vec::new();
    match special.area {
        MonsterSpecialArea::Box { length, width } => {
            let Some(spot) = spots.first() else {
                return parts;
            };
            let yaw = special_box_yaw(feet, *spot);
            let since = seconds - special.hit_seconds;
            if since < 0.0 {
                let progress = seconds / special.hit_seconds;
                parts.extend(box_parts(
                    &telegraph,
                    *spot,
                    yaw,
                    (length, width),
                    progress,
                    None,
                ));
            } else if since < BOX_FLASH_SECONDS {
                let flash = Some(1.0 - since / BOX_FLASH_SECONDS);
                parts.extend(box_parts(
                    &telegraph,
                    *spot,
                    yaw,
                    (length, width),
                    1.0,
                    flash,
                ));
            }
            return parts;
        }
        MonsterSpecialArea::Shockwave(wave) => {
            let Some(spot) = spots.first() else {
                return parts;
            };
            let since = seconds - special.hit_seconds;
            if since < 0.0 {
                let progress = seconds / special.hit_seconds;
                parts.extend(circle_parts(&telegraph, 0, *spot, special.radius, progress));
            } else if let Some(front) = shockwave_front(&wave, special.radius, since)
                && front > wave.width * 0.25
            {
                let fade = 1.0 - 0.6 * front / special.radius;
                parts.push(MarkPart {
                    name: "mark_0_shockwave".to_string(),
                    transform: Transform::from_translation(*spot + Vec3::Y * CRACK_LIFT),
                    visual: PartVisual::Ring(DiscVisual {
                        radius: front,
                        inner_radius: (front - wave.width).max(front * 0.05),
                        color: rgb(wave.color),
                        opacity: (wave.opacity * fade).clamp(0.0, 1.0),
                    }),
                });
            }
            return parts;
        }
        MonsterSpecialArea::Circles => {}
    }
    for (index, spot) in spots.iter().enumerate() {
        let hit = spot_hit_seconds(special, index);
        let ground = Transform::from_translation(*spot + Vec3::Y * MARK_LIFT);
        if let Some(rockfall) = telegraph.rockfall {
            if let Some(dust) = impact_dust(&rockfall, special.radius, seconds, hit) {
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
            let mut rocks = falling_rocks(&rockfall, special.radius, seconds, hit);
            rocks.extend(impact_debris(&rockfall, special.radius, seconds, hit));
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
        if let Some(crystals) = telegraph.crystals {
            let pieces = rising_crystals(&crystals, special.radius, seconds - hit);
            for (crystal, piece) in pieces.iter().enumerate() {
                parts.push(MarkPart {
                    name: format!("mark_{index}_crystal_{crystal}"),
                    transform: Transform::from_translation(*spot + piece.offset)
                        .with_rotation(piece.rotation),
                    visual: PartVisual::Crystal(CrystalVisual {
                        size: piece.size,
                        color: rgb(crystals.color),
                        glow: crystals.glow,
                    }),
                });
            }
        }
        if seconds < hit {
            let progress = seconds / hit;
            parts.extend(circle_parts(
                &telegraph,
                index,
                *spot,
                special.radius,
                progress,
            ));
        }
    }
    parts
}

/// The special a monster shows now on this machine and where (`None`: none), from its shared
/// marks while they last, else from what this machine kept until everything after the last hit
/// is drawn.
fn shown_special(
    kept: Option<&MarkParts>,
    monster: &Monster,
    special: &MonsterSpecial,
    marks: Option<&MonsterMark>,
    feet: Vec3,
    clock: Option<f32>,
    frame_seconds: f32,
) -> Option<MarkParts> {
    let use_now = (monster.special, monster.specials);
    let running = matches!(monster.mode, Mode::Special | Mode::SpecialRecover);
    // Which use of the special: the count reached at its hit names the same use as before it.
    let same_use = |kept: &MarkParts| {
        kept.special.0 == use_now.0
            && (kept.special.1 == use_now.1 || kept.special.1 + 1 == use_now.1)
    };
    let seconds = match (clock, kept) {
        (Some(seconds), _) => seconds,
        (None, Some(kept)) if same_use(kept) => kept.seconds + frame_seconds,
        (None, _) => 0.0,
    };
    let use_id = match kept {
        Some(kept) if same_use(kept) => kept.special,
        _ => use_now,
    };
    let clocked = clock.is_some() || kept.is_some_and(|kept| same_use(kept) && kept.clocked);
    match marks {
        Some(MonsterMark(marks)) if running => Some(MarkParts {
            spots: spots_in_order(special, feet, marks),
            feet,
            special: use_id,
            seconds,
            clocked,
            ..Default::default()
        }),
        _ => {
            let kept = kept.filter(|kept| same_use(kept) && clocked)?;
            (seconds < special_drawn_until(special, kept.spots.len())).then(|| MarkParts {
                spots: kept.spots.clone(),
                feet: kept.feet,
                special: kept.special,
                seconds,
                clocked,
                ..Default::default()
            })
        }
    }
}

/// Draws each special's telegraph on every spot from its start to that spot's hit, and what
/// follows the hits (boulders, dust, crystals, a box's flash, a shockwave's ring) until it is over
/// (from the spots kept here once the shared marks go), then takes it away (every machine).
// A system: its queries are its input.
#[allow(clippy::type_complexity, clippy::too_many_arguments)]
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
    time: Res<Time>,
    mut shown: Local<BTreeMap<Entity, MarkParts>>,
    mut discs: Query<(&mut Transform, &mut DiscVisual), (With<MonsterMarkOf>, Without<Monster>)>,
    mut boxes: Query<
        (&mut Transform, &mut BoxVisual),
        (With<MonsterMarkOf>, Without<Monster>, Without<DiscVisual>),
    >,
    mut rects: Query<
        (&mut Transform, &mut GroundRectVisual),
        (
            With<MonsterMarkOf>,
            Without<Monster>,
            Without<DiscVisual>,
            Without<BoxVisual>,
        ),
    >,
    mut crystals: Query<
        (&mut Transform, &mut CrystalVisual),
        (
            With<MonsterMarkOf>,
            Without<Monster>,
            Without<DiscVisual>,
            Without<BoxVisual>,
            Without<GroundRectVisual>,
        ),
    >,
    mut commands: Commands,
) {
    let frame_seconds = time.delta_secs();
    let mut wanted = BTreeMap::new();
    for (entity, name, monster, transform, mark, health, animator) in &monsters {
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        let Some(special) = kind.specials.get(monster.special as usize) else {
            continue;
        };
        if !health.is_none_or(|health| health.is_alive()) {
            continue;
        }
        let feet = kind.body(*players).feet(transform.translation);
        let Some(mut now) = shown_special(
            shown.get(&entity),
            monster,
            special,
            mark,
            feet,
            special_seconds(animator),
            frame_seconds,
        ) else {
            continue;
        };
        let parts = mark_parts(special, now.feet, &now.spots, now.seconds);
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
                            PartVisual::Crack(visual) | PartVisual::Chip(visual) => {
                                spawned.insert(*visual);
                            }
                            PartVisual::Rock(visual) => {
                                spawned.insert((*visual, MonsterRock));
                            }
                            PartVisual::Dust(disc) => {
                                spawned.insert((*disc, MonsterDust));
                            }
                            PartVisual::Area(rect) => {
                                spawned.insert((*rect, MonsterMarkCircle));
                            }
                            PartVisual::Strip(rect) => {
                                spawned.insert(*rect);
                            }
                            PartVisual::Crystal(visual) => {
                                spawned.insert((*visual, MonsterCrystal));
                            }
                            PartVisual::Ring(disc) => {
                                spawned.insert((*disc, MonsterShockwaveRing));
                            }
                        }
                        spawned.id()
                    })
                    .collect()
            }
        };
        for (part, wanted_part) in entities.iter().zip(&parts) {
            match &wanted_part.visual {
                PartVisual::Circle(disc)
                | PartVisual::Rim(disc)
                | PartVisual::Dust(disc)
                | PartVisual::Ring(disc) => {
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
                PartVisual::Crystal(wanted_crystal) => {
                    if let Ok((mut at, mut visual)) = crystals.get_mut(*part) {
                        if *at != wanted_part.transform {
                            *at = wanted_part.transform;
                        }
                        if *visual != *wanted_crystal {
                            *visual = *wanted_crystal;
                        }
                    }
                }
                PartVisual::Area(rect) | PartVisual::Strip(rect) => {
                    if let Ok((mut at, mut visual)) = rects.get_mut(*part) {
                        if *at != wanted_part.transform {
                            *at = wanted_part.transform;
                        }
                        if *visual != *rect {
                            *visual = *rect;
                        }
                    }
                }
            }
        }
        now.entities = entities;
        now.names = names;
        wanted.insert(entity, now);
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
            crystals: None,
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
            aim: MonsterSpecialAim::Feet,
            area: MonsterSpecialArea::Circles,
            stagger_seconds: 0.0,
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
            aim: MonsterSpecialAim::Feet,
            area: MonsterSpecialArea::Circles,
            stagger_seconds: 0.0,
        };
        let spots = [Vec3::ZERO, Vec3::X * 3.0];
        let count = |parts: &[MarkPart], what: fn(&PartVisual) -> bool| {
            parts.iter().filter(|part| what(&part.visual)).count()
        };
        let early = mark_parts(&special, Vec3::ZERO, &spots, 0.5);
        assert_eq!(count(&early, |v| matches!(v, PartVisual::Circle(_))), 2);
        assert_eq!(count(&early, |v| matches!(v, PartVisual::Rim(_))), 2);
        assert_eq!(
            count(&early, |v| matches!(v, PartVisual::Crack(_))),
            2 * 6 * 3
        );
        assert_eq!(count(&early, |v| matches!(v, PartVisual::Rock(_))), 0);
        let falling = mark_parts(&special, Vec3::ZERO, &spots, 1.8);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Rock(_))), 4);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Chip(_))), 4);
        assert_eq!(count(&falling, |v| matches!(v, PartVisual::Dust(_))), 0);
        // At the impact: no circle any more, the boulders down, dust and debris on every spot.
        let impact = mark_parts(&special, Vec3::ZERO, &spots, 2.1);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Circle(_))), 0);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Crack(_))), 0);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Rock(_))), 4);
        assert_eq!(count(&impact, |v| matches!(v, PartVisual::Dust(_))), 2);
        assert_eq!(
            count(&impact, |v| matches!(v, PartVisual::Chip(_))),
            4 + 2 * DEBRIS_PER_SPOT as usize
        );
        assert!(
            mark_parts(&special, Vec3::ZERO, &spots, 2.5).is_empty(),
            "cleared quickly"
        );
    }

    fn shaped(area: MonsterSpecialArea, crystals: Option<MonsterCrystals>) -> MonsterSpecial {
        MonsterSpecial {
            damage: 10,
            min_range: 2.0,
            max_range: 7.0,
            hit_seconds: 2.0,
            recover_seconds: 1.5,
            cooldown_seconds: [12.0, 18.0],
            radius: 7.0,
            telegraph: MonsterMarkTelegraph {
                crystals,
                ..telegraph()
            },
            relocate: None,
            spots: None,
            aim: MonsterSpecialAim::Itself,
            area,
            stagger_seconds: 0.0,
        }
    }

    fn kinds(parts: &[MarkPart]) -> Vec<&'static str> {
        parts
            .iter()
            .map(|part| match part.visual {
                PartVisual::Area(_) => "area",
                PartVisual::Strip(_) => "strip",
                PartVisual::Crystal(_) => "crystal",
                PartVisual::Ring(_) => "ring",
                PartVisual::Circle(_) => "circle",
                _ => "other",
            })
            .collect()
    }

    #[test]
    fn a_box_shows_its_area_until_the_hit_then_a_short_flash_then_nothing() {
        let special = MonsterSpecial {
            aim: MonsterSpecialAim::Ahead { distance: 2.0 },
            ..shaped(
                MonsterSpecialArea::Box {
                    length: 3.0,
                    width: 3.0,
                },
                None,
            )
        };
        let spots = [Vec3::new(2.0, 0.0, 0.0)];
        let before = mark_parts(&special, Vec3::ZERO, &spots, 1.0);
        assert_eq!(
            kinds(&before)
                .iter()
                .filter(|kind| **kind == "area")
                .count(),
            1
        );
        assert!(kinds(&before).contains(&"strip"));
        assert!(
            !mark_parts(&special, Vec3::ZERO, &spots, 2.1).is_empty(),
            "the flash"
        );
        assert!(mark_parts(&special, Vec3::ZERO, &spots, 2.01 + BOX_FLASH_SECONDS).is_empty());
    }

    #[test]
    fn a_shockwave_shows_its_reach_until_the_hit_then_only_its_travelling_ring() {
        let special = shaped(
            MonsterSpecialArea::Shockwave(MonsterShockwave {
                speed: 7.0,
                width: 0.6,
                clear_height: 0.35,
                color: [0.4, 0.9, 1.0],
                opacity: 0.7,
            }),
            None,
        );
        let spots = [Vec3::ZERO];
        assert!(kinds(&mark_parts(&special, Vec3::ZERO, &spots, 1.0)).contains(&"circle"));
        let ring = mark_parts(&special, Vec3::ZERO, &spots, 2.5);
        assert_eq!(kinds(&ring), ["ring"]);
        let PartVisual::Ring(disc) = ring[0].visual else {
            unreachable!()
        };
        assert!((disc.radius - 3.5).abs() < 1e-4);
        assert!(mark_parts(&special, Vec3::ZERO, &spots, 3.1).is_empty());
    }

    #[test]
    fn staggered_crystals_rise_on_each_spot_at_its_own_hit() {
        let special = MonsterSpecial {
            radius: 0.9,
            stagger_seconds: 0.25,
            aim: MonsterSpecialAim::Feet,
            ..shaped(
                MonsterSpecialArea::Circles,
                Some(MonsterCrystals {
                    count: 3,
                    height: 1.5,
                    width: 0.4,
                    rise_seconds: 0.2,
                    rest_seconds: 0.6,
                    color: [0.4, 0.9, 1.0],
                    glow: 2.0,
                }),
            )
        };
        let spots = [Vec3::ZERO, Vec3::X * 2.0];
        let count = |seconds| {
            kinds(&mark_parts(&special, Vec3::ZERO, &spots, seconds))
                .iter()
                .filter(|kind| **kind == "crystal")
                .count()
        };
        assert_eq!(count(1.9), 0);
        assert_eq!(
            count(2.1),
            3,
            "the first spot's crystals, the second still marked"
        );
        assert_eq!(count(2.3), 6);
        assert_eq!(count(2.9), 3, "the first spot's are gone");
        assert!((special_drawn_until(&special, 2) - 3.05).abs() < 1e-5);
    }

    #[test]
    fn a_spots_crystals_are_a_cluster_of_shards_at_different_heights_and_tilts() {
        let crystals = MonsterCrystals {
            count: 6,
            height: 1.4,
            width: 0.3,
            rise_seconds: 0.2,
            rest_seconds: 0.9,
            color: [0.2, 0.7, 1.0],
            glow: 1.0,
        };
        let pieces = rising_crystals(&crystals, 1.4, 0.5);
        assert_eq!(pieces.len(), 6);
        let tip =
            |piece: &RockPiece| piece.offset + piece.rotation * Vec3::Y * (piece.size.y / 2.0);
        let base =
            |piece: &RockPiece| piece.offset - piece.rotation * Vec3::Y * (piece.size.y / 2.0);
        let tallest = pieces
            .iter()
            .map(|piece| tip(piece).y)
            .fold(f32::MIN, f32::max);
        assert!(
            tallest <= crystals.height + 1e-4,
            "no tip above {}",
            crystals.height
        );
        assert!(
            (tip(&pieces[0]).y - tallest).abs() < 1e-4,
            "the middle shard is the tallest"
        );
        let mut heights: Vec<i32> = pieces.iter().map(|p| (p.size.y * 100.0) as i32).collect();
        heights.sort();
        heights.dedup();
        assert!(heights.len() >= 3, "several heights: {heights:?}");
        let mut leans: Vec<i32> = pieces
            .iter()
            .map(|p| ((p.rotation * Vec3::Y).angle_between(Vec3::Y) * 100.0) as i32)
            .collect();
        leans.sort();
        leans.dedup();
        assert!(leans.len() >= 3, "several tilts: {leans:?}");
        for piece in &pieces[1..] {
            let out = Vec2::new(base(piece).x, base(piece).z).length();
            assert!(out <= 1.4 * 0.3, "a tight cluster: {out}");
            let lean_out = Vec2::new(tip(piece).x, tip(piece).z).length();
            assert!(lean_out > out, "each ring shard leans outward");
            assert!(
                base(piece).y.abs() < 1e-4,
                "standing on the ground once grown"
            );
        }
    }
}
