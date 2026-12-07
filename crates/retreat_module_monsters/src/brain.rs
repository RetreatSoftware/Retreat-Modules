//! What a monster does each tick: the pure rule [`decide`], then moving, facing and swinging.

use std::collections::BTreeMap;

use bevy::math::ops;
use bevy::prelude::*;
use retreat_combat_kit::{Swing, swing_hits};
use retreat_engine_api::{
    Intangible, NavGrid, NavGridSettings, PhysicsVelocitySet, RemovePhysicsBody, RetiredEntity,
    nav_boxes_from_world,
};
use retreat_gameplay_api::{
    CharacterSize, CombatFaction, Health, HitKind, LookAngles, MapAreas, MonsterSpots,
    is_authority, ticks_from_seconds,
};
use serde::{Deserialize, Serialize};

use crate::looks::play_swing;
use crate::{Monster, MonstersConfig};

/// What a monster is doing.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum Mode {
    Idle,
    /// It just noticed a player (from `Idle`): it stands facing it for its kind's
    /// `notice_seconds`, then chases.
    Notice,
    Chase,
    /// A ranged kind only: a player came nearer than its `keep_distance`, so it backs away
    /// without turning (its `walk_back` clip) until it has room to attack again.
    Back,
    Windup,
    Recover,
    Return,
    /// Its special, from the start to the hit (a kind with `MonsterKind::special`): the target's
    /// spot is marked and it does not turn.
    Special,
    /// Standing after its special's hit.
    SpecialRecover,
}

impl Mode {
    pub fn word(self) -> &'static str {
        match self {
            Mode::Idle => "idle",
            Mode::Notice => "notice",
            Mode::Chase => "chase",
            Mode::Back => "back",
            Mode::Windup => "windup",
            Mode::Recover => "recover",
            Mode::Return => "return",
            Mode::Special => "special",
            Mode::SpecialRecover => "special_recover",
        }
    }
}

/// What the brain knows of a kind's special this tick.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SpecialSenses {
    /// It starts with its target this far away or more (on the ground plane) ...
    pub min_range: f32,
    /// ... and this far or less.
    pub max_range: f32,
    /// Ticks from the start to the hit.
    pub hit_ticks: u32,
    pub recover_ticks: u32,
    /// Its cooldown is over.
    pub ready: bool,
}

/// What a monster knows this tick (horizontal positions matter; heights are ignored).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Senses {
    pub mode: Mode,
    /// Ticks left of a wind-up or recovery.
    pub timer: u32,
    pub position: Vec3,
    pub home: Vec3,
    /// The player it should go for (nearest noticed, in its area), if any.
    pub target: Option<Vec3>,
    pub reach: f32,
    pub leash: f32,
    pub windup_ticks: u32,
    pub recover_ticks: u32,
    /// Ticks it stands noticing a player before a chase (0: it chases at once).
    pub notice_ticks: u32,
    /// A ranged kind's `keep_distance` (`None`: it fights in melee). A target nearer than this
    /// makes it back away, and its aim stays where it was through the wind-up (committed).
    pub keep_distance: Option<f32>,
    /// It does not turn through its wind-up or at the hit (a ranged kind, or a melee kind with a
    /// committed strike): what the player saw it aim at is where the attack goes.
    pub commit_aim: bool,
    /// An area kind's burst is still cooling down: with a target in reach it stands facing it
    /// instead of winding up.
    pub cooling: bool,
    /// A kind's special (`None`: it has one attack).
    pub special: Option<SpecialSenses>,
}

/// What it does.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Decision {
    pub mode: Mode,
    pub timer: u32,
    /// Where to walk (`None`: stand).
    pub walk_to: Option<Vec3>,
    /// Where to look.
    pub face: Option<Vec3>,
    /// The swing lands this tick.
    pub swing: bool,
    /// The special lands this tick.
    pub special_hit: bool,
    /// Back home: full health again.
    pub heal: bool,
}

/// How near home counts as home.
const HOME_TOLERANCE: f32 = 0.6;

/// Where a ranged monster backs away to: straight away from `target`, far enough to be its
/// `keep_distance` away with a metre to spare (a short goal, found again every tick). Pure.
fn backing_away_to(senses: Senses, target: Vec3) -> Vec3 {
    let keep = senses.keep_distance.unwrap_or_default();
    let away = (senses.position - target)
        .with_y(0.0)
        .try_normalize()
        .unwrap_or(Vec3::Z);
    let distance = flat_distance(senses.position, target);
    senses.position + away * ((keep - distance).max(0.0) + 1.0)
}

fn flat_distance(a: Vec3, b: Vec3) -> f32 {
    a.xz().distance(b.xz())
}

/// Which of `specials` starts now against a target `distance` metres away (on the ground plane),
/// pure: none while `gap` ticks are left since the last special; otherwise the first whose
/// cooldown is over (`cooldowns`, missing entries ready) and whose band holds the distance.
pub fn pick_special(
    specials: &[crate::MonsterSpecial],
    cooldowns: &[u32],
    gap: u32,
    distance: f32,
) -> Option<usize> {
    if gap > 0 {
        return None;
    }
    specials.iter().enumerate().position(|(index, special)| {
        cooldowns.get(index).copied().unwrap_or(0) == 0
            && special.min_range <= distance
            && distance <= special.max_range
    })
}

/// The behaviour rule (pure; see the module docs).
pub fn decide(senses: Senses) -> Decision {
    let stand = |mode, timer| Decision {
        mode,
        timer,
        walk_to: None,
        face: senses.target,
        swing: false,
        special_hit: false,
        heal: false,
    };
    let leashed = flat_distance(senses.position, senses.home) > senses.leash;
    match senses.mode {
        // A committed aim (ranged kinds, committed strikes): it does not turn through the wind-up
        // or the hit, so what the player saw it aim at is where the attack goes.
        Mode::Windup => {
            let keep_aim = senses.commit_aim;
            let turn = |decision: Decision| Decision {
                face: if keep_aim { None } else { decision.face },
                ..decision
            };
            if senses.timer > 1 {
                turn(stand(Mode::Windup, senses.timer - 1))
            } else {
                turn(Decision {
                    swing: true,
                    ..stand(Mode::Recover, senses.recover_ticks.max(1))
                })
            }
        }
        Mode::Recover => {
            if senses.timer > 1 {
                stand(Mode::Recover, senses.timer - 1)
            } else {
                stand(Mode::Chase, 0)
            }
        }
        // The special's target spot was locked at its start: it never turns until the hit.
        Mode::Special => {
            if senses.timer > 1 {
                Decision {
                    face: None,
                    ..stand(Mode::Special, senses.timer - 1)
                }
            } else {
                let recover = senses.special.map_or(1, |special| special.recover_ticks);
                Decision {
                    face: None,
                    special_hit: true,
                    ..stand(Mode::SpecialRecover, recover.max(1))
                }
            }
        }
        Mode::SpecialRecover => {
            if senses.timer > 1 {
                stand(Mode::SpecialRecover, senses.timer - 1)
            } else {
                stand(Mode::Chase, 0)
            }
        }
        Mode::Notice => match senses.target {
            None => stand(Mode::Idle, 0),
            Some(_) if senses.timer > 1 => stand(Mode::Notice, senses.timer - 1),
            Some(_) => stand(Mode::Chase, 0),
        },
        Mode::Return => {
            if flat_distance(senses.position, senses.home) <= HOME_TOLERANCE {
                Decision {
                    heal: true,
                    face: None,
                    ..stand(Mode::Idle, 0)
                }
            } else {
                Decision {
                    walk_to: Some(senses.home),
                    face: Some(senses.home),
                    ..stand(Mode::Return, 0)
                }
            }
        }
        Mode::Idle | Mode::Chase | Mode::Back => match senses.target {
            Some(_) if leashed => Decision {
                walk_to: Some(senses.home),
                face: Some(senses.home),
                ..stand(Mode::Return, 0)
            },
            // First sight from rest: it notices before anything else.
            Some(_) if senses.mode == Mode::Idle && senses.notice_ticks > 0 => {
                stand(Mode::Notice, senses.notice_ticks)
            }
            // Its special is ready and the player in its band: it marks the player's spot.
            Some(target)
                if senses.special.is_some_and(|special| {
                    let distance = flat_distance(senses.position, target);
                    special.ready && special.min_range <= distance && distance <= special.max_range
                }) =>
            {
                let ticks = senses.special.map_or(1, |special| special.hit_ticks);
                stand(Mode::Special, ticks.max(1))
            }
            // A ranged monster keeps its distance: too near, it backs straight away from the
            // player (facing it) until it has room to spit again.
            Some(target)
                if senses
                    .keep_distance
                    .is_some_and(|keep| flat_distance(senses.position, target) < keep) =>
            {
                Decision {
                    walk_to: Some(backing_away_to(senses, target)),
                    ..stand(Mode::Back, 0)
                }
            }
            // In reach while its last burst cools down: it stands facing the player.
            Some(target)
                if senses.cooling && flat_distance(senses.position, target) <= senses.reach =>
            {
                stand(Mode::Chase, 0)
            }
            Some(target) if flat_distance(senses.position, target) <= senses.reach => {
                stand(Mode::Windup, senses.windup_ticks.max(1))
            }
            Some(target) => Decision {
                walk_to: Some(target),
                ..stand(Mode::Chase, 0)
            },
            None if flat_distance(senses.position, senses.home) > HOME_TOLERANCE => Decision {
                walk_to: Some(senses.home),
                face: Some(senses.home),
                ..stand(Mode::Return, 0)
            },
            None => stand(Mode::Idle, 0),
        },
    }
}

/// A monster's memory on the authoritative machine (not shared: clients never think for it).
#[derive(Component, Debug, Clone, Default, PartialEq)]
pub(crate) struct Brain {
    pub timer: u32,
    pub home: Vec3,
    pub path: Vec<Vec3>,
    pub path_goal: Option<Vec3>,
    pub repath_ticks: u32,
    /// Ticks since its current (or last) wind-up began.
    pub windup_age: u32,
    /// The wind-up ages at which its hits landed since that wind-up began (`assert.monster_bite`).
    pub bite_hits: Vec<u32>,
    /// The wind-up ages at which its projectiles left since that wind-up began
    /// (`assert.monster_release`; a ranged kind only).
    pub releases: Vec<u32>,
    /// Ticks until an area kind may burst again (counted from its last burst).
    pub cooldown: u32,
    /// Ticks until each of its specials may start again (counted from that special's hit), in the
    /// order of `MonsterKind::specials` (missing entries count 0: ready).
    pub special_cooldowns: Vec<u32>,
    /// Ticks until any special may start again (`MonsterKind::special_gap_seconds` after the last
    /// special's last damage).
    pub special_gap: u32,
    /// The spots its current special marked (players' feet at the start, the target's first, or
    /// the one spot ahead or at its feet), until its last damage; empty otherwise.
    pub marks: Vec<Vec3>,
    /// Who the current special has hurt (each at most once per special).
    pub special_struck: Vec<Entity>,
    /// The wind-up age at which its last special moved it to the mark, and its feet there
    /// (`assert.monster_relocated`).
    pub relocated: Option<(u32, Vec3)>,
}

/// One navigation grid per area that has monster spots, built once from the map's boxes.
#[derive(Resource, Debug, Clone, Default)]
pub(crate) struct AreaGrids {
    pub built: bool,
    pub grids: BTreeMap<String, NavGrid>,
}

/// A path is found again this often, or when its goal moved farther than [`REPATH_DISTANCE`].
const REPATH_TICKS: u32 = 16;
const REPATH_DISTANCE: f32 = 1.0;
/// A path point counts as reached this near.
const POINT_REACHED: f32 = 0.3;

fn build_grids(world: &mut World) {
    let spots = world.resource::<MonsterSpots>().0.clone();
    let areas = world.resource::<MapAreas>().clone();
    if spots.is_empty() {
        return;
    }
    let boxes = nav_boxes_from_world(world);
    if boxes.is_empty() {
        return;
    }
    let size = *world.resource::<CharacterSize>();
    let cell = world.resource::<MonstersConfig>().nav_cell;
    let mut grids = BTreeMap::new();
    for spot in &spots {
        let Some(area) = areas.at(spot.feet) else {
            continue;
        };
        if grids.contains_key(&area.id.0) {
            continue;
        }
        let settings = NavGridSettings {
            min: area.min,
            max: area.max,
            cell,
            floor_y: spot.feet.y,
            agent_radius: size.radius,
            agent_height: size.height,
            step_height: 0.35,
        };
        match settings.validate() {
            Ok(()) => {
                grids.insert(area.id.0.clone(), NavGrid::from_boxes(settings, &boxes));
            }
            Err(problem) => error!("monsters: no navigation in area `{}`: {problem}", area.id.0),
        }
    }
    let mut built = world.resource_mut::<AreaGrids>();
    built.grids = grids;
    built.built = true;
}

fn yaw_towards(from: Vec3, to: Vec3) -> Option<f32> {
    let direction = (to - from).with_y(0.0).try_normalize()?;
    Some(ops::atan2(-direction.x, -direction.z))
}

/// Every living monster thinks, moves and maybe swings (authoritative machine).
pub(crate) fn think(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    if !world.resource::<AreaGrids>().built {
        build_grids(world);
    }
    let areas = world.resource::<MapAreas>().clone();
    let config = world.resource::<MonstersConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let mut players_query = world.query_filtered::<(&Name, &Transform, &CombatFaction, &Health), (
        Without<RetiredEntity>,
        Without<Intangible>,
        Without<RemovePhysicsBody>,
    )>();
    let mut players: Vec<(String, Vec3)> = players_query
        .iter(world)
        .filter(|(_, _, faction, health)| **faction == CombatFaction::Player && health.is_alive())
        .map(|(name, transform, ..)| (name.to_string(), transform.translation))
        .collect();
    players.sort_by(|a, b| a.0.cmp(&b.0));
    let mut monsters_query = world
        .query_filtered::<(Entity, &Name, &Monster, &Health, &Transform), (
            With<Brain>,
            Without<RetiredEntity>,
            Without<RemovePhysicsBody>,
        )>();
    let mut monsters: Vec<(String, Entity, Monster, Vec3)> = monsters_query
        .iter(world)
        .filter(|(.., health, _)| health.is_alive())
        .map(|(entity, name, monster, _, transform)| {
            (
                name.to_string(),
                entity,
                monster.clone(),
                transform.translation,
            )
        })
        .collect();
    monsters.sort_by(|a, b| a.0.cmp(&b.0));
    for (name, entity, monster, position) in monsters {
        let Some(kind) = config.kind(&monster.kind).cloned() else {
            continue;
        };
        let area = areas.at(position).map(|area| area.id.0.clone());
        let target = players
            .iter()
            .filter(|(_, at)| areas.at(*at).map(|a| a.id.0.clone()) == area)
            .map(|(_, at)| (flat_distance(*at, position), *at))
            .filter(|(distance, _)| *distance <= kind.notice_radius)
            .min_by(|a, b| a.0.total_cmp(&b.0))
            .map(|(_, at)| at);
        let mut brain = world.get::<Brain>(entity).cloned().expect("queried");
        brain.cooldown = brain.cooldown.saturating_sub(1);
        for cooldown in &mut brain.special_cooldowns {
            *cooldown = cooldown.saturating_sub(1);
        }
        brain.special_gap = brain.special_gap.saturating_sub(1);
        // The special that runs, or the one that would start now (its target in its band).
        let running = matches!(monster.mode, Mode::Special | Mode::SpecialRecover);
        let chosen = if running {
            Some(monster.special as usize)
        } else {
            target.and_then(|target| {
                pick_special(
                    &kind.specials,
                    &brain.special_cooldowns,
                    brain.special_gap,
                    flat_distance(position, target),
                )
            })
        };
        let chosen_special = chosen.and_then(|index| kind.specials.get(index).copied());
        let decision = decide(Senses {
            mode: monster.mode,
            timer: brain.timer,
            position,
            home: brain.home,
            target,
            reach: kind.attack.reach,
            leash: kind.leash_radius,
            windup_ticks: ticks_from_seconds(kind.attack.windup_seconds, timestep),
            recover_ticks: ticks_from_seconds(kind.attack.recover_seconds, timestep),
            notice_ticks: ticks_from_seconds(kind.notice_seconds, timestep),
            keep_distance: kind.ranged.as_ref().map(|ranged| ranged.keep_distance),
            commit_aim: kind.attack.commit_aim
                || kind.sweep.is_some()
                || kind.ranged.is_some()
                || kind.strike.is_some()
                || kind.area.is_some(),
            cooling: brain.cooldown > 0,
            special: chosen_special.map(|special| SpecialSenses {
                min_range: special.min_range,
                max_range: special.max_range,
                hit_ticks: ticks_from_seconds(special.hit_seconds, timestep),
                recover_ticks: ticks_from_seconds(special.recover_seconds, timestep),
                // Chosen only when ready (or already running).
                ready: true,
            }),
        });
        brain.timer = decision.timer;
        let starts = |mode: Mode| decision.mode == mode && monster.mode != mode;
        if starts(Mode::Windup) || starts(Mode::Special) {
            brain.windup_age = 0;
            brain.bite_hits.clear();
            brain.releases.clear();
        } else if matches!(
            monster.mode,
            Mode::Windup | Mode::Recover | Mode::Special | Mode::SpecialRecover
        ) {
            brain.windup_age += 1;
        }
        // The special's start: the target's feet (and with `spots` the nearest other players' in
        // range) are marked, locked until the hit.
        if starts(Mode::Special)
            && let Some(special) = chosen_special
        {
            let players_size = *world.resource::<CharacterSize>();
            let in_area: Vec<Vec3> = players
                .iter()
                .filter(|(_, at)| areas.at(*at).map(|a| a.id.0.clone()) == area)
                .map(|(_, at)| *at)
                .collect();
            let feet = kind.body(*world.resource::<CharacterSize>()).feet(position);
            brain.marks = target
                .map(|target| {
                    crate::special::special_marks(
                        &special,
                        feet,
                        players_size.feet(target),
                        &in_area
                            .iter()
                            .map(|at| players_size.feet(*at))
                            .collect::<Vec<_>>(),
                    )
                })
                .unwrap_or_default();
            brain.relocated = None;
            brain.special_struck.clear();
        }
        // Chasing runs; walking home and backing away each go at their own pace.
        let speed = match decision.mode {
            Mode::Return => kind.speed_home(),
            Mode::Back => kind.ranged.as_ref().map_or(kind.speed, |r| r.back_speed),
            _ => kind.speed,
        };
        let velocity = match decision.walk_to {
            Some(goal) => step_towards(world, &mut brain, area.as_deref(), position, goal)
                .map_or(Vec3::ZERO, |direction| direction * speed),
            None => {
                brain.path.clear();
                brain.path_goal = None;
                Vec3::ZERO
            }
        };
        // It looks where it walks, except while backing away: a ranged monster keeps the player
        // in front of it and steps backwards (what its `walk_back` clip shows).
        let face = if velocity != Vec3::ZERO && decision.mode != Mode::Back {
            Some(position + velocity)
        } else {
            decision.face
        };
        let mut next = monster.clone();
        next.mode = decision.mode;
        if decision.swing {
            next.swings += 1;
        }
        if decision.special_hit {
            next.specials += 1;
        }
        if starts(Mode::Special)
            && let Some(index) = chosen
        {
            next.special = index as u32;
        }
        let look = world.get::<LookAngles>(entity).copied().unwrap_or_default();
        let yaw = face
            .and_then(|face| yaw_towards(position, face))
            .unwrap_or(look.yaw);
        let mut entity_mut = world.entity_mut(entity);
        entity_mut.insert((brain, PhysicsVelocitySet(velocity)));
        if look.yaw != yaw {
            entity_mut.insert(LookAngles { yaw, pitch: 0.0 });
        }
        if next != monster {
            entity_mut.insert(next.clone());
        }
        if decision.heal
            && let Some(mut health) = world.get::<Health>(entity).copied()
        {
            // Home again: whole, and who hurt it before no longer counts.
            health.restore();
            world
                .entity_mut(entity)
                .insert(health)
                .remove::<crate::life::DamageTally>();
        }
        if let Some(special) = kind.specials.get(next.special as usize).copied() {
            let body = kind.body(*world.resource::<CharacterSize>());
            crate::special::special_tick(world, entity, &special, body, decision.mode, timestep);
            if decision.special_hit {
                let cooldown =
                    crate::special::special_cooldown_seconds(&special, &name, next.specials);
                let after_hit = special.last_hit_seconds() - special.hit_seconds;
                if let Some(mut brain) = world.get_mut::<Brain>(entity) {
                    let index = next.special as usize;
                    if brain.special_cooldowns.len() <= index {
                        brain.special_cooldowns.resize(index + 1, 0);
                    }
                    brain.special_cooldowns[index] = ticks_from_seconds(cooldown, timestep);
                    brain.special_gap =
                        ticks_from_seconds(after_hit + kind.special_gap_seconds, timestep);
                }
            }
        }
        if decision.swing
            && let Some(area) = kind.area
        {
            let age = brain_age_of(world, entity);
            if let Some(mut brain) = world.get_mut::<Brain>(entity) {
                brain.releases.push(age);
                brain.cooldown = ticks_from_seconds(area.cooldown_seconds, timestep);
            }
            let damage = crate::scaled(
                kind.attack.damage,
                world
                    .get::<crate::life::Strength>(entity)
                    .map_or(1.0, |strength| strength.0),
            );
            let size = kind.body(*world.resource::<CharacterSize>());
            crate::burst::burst_hits(
                world,
                entity,
                position,
                size.feet(position),
                area.radius,
                damage,
            );
        } else if decision.swing && kind.ranged.is_some() {
            let age = brain_age_of(world, entity);
            if let Some(mut brain) = world.get_mut::<Brain>(entity) {
                brain.releases.push(age);
            }
            crate::shots::release_projectile(
                world,
                &name,
                entity,
                position,
                yaw,
                &kind,
                next.swings,
            );
        } else if decision.swing {
            let (forward, right) = retreat_gameplay_api::horizontal_axes(yaw);
            let shape = swing_shape(&kind, forward, -right);
            let swing = Swing {
                attacker: entity,
                origin: position,
                forward: shape.forward,
                arc_degrees: shape.arc_degrees,
                reach: shape.reach,
                radius: shape.radius,
                rays: shape.rays,
                damage: crate::scaled(
                    kind.attack.damage,
                    world
                        .get::<crate::life::Strength>(entity)
                        .map_or(1.0, |strength| strength.0),
                ),
                kind: HitKind::Melee,
            };
            swing_hits(world, &swing, 0.0);
            play_swing(world, &name, position, forward, &kind, next.swings);
        }
    }
}

/// Where a melee hit is swept: its direction, arc, length, ball radius and ball count.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SwingShape {
    pub forward: Vec3,
    pub arc_degrees: f32,
    pub reach: f32,
    pub radius: f32,
    pub rays: u32,
}

/// The melee hit of `kind` facing `forward` (`left` its left), pure: a committed strike sweeps
/// one ball of its radius from the body to its spot; a sweep crosses its own arc (centred between
/// its two bearings) with balls whose outer edge reaches its tip; otherwise the arc swing of the
/// attack's arc, 0.3 m balls out to its reach plus 0.3 m.
pub fn swing_shape(kind: &crate::MonsterKind, forward: Vec3, left: Vec3) -> SwingShape {
    if let Some(sweep) = &kind.sweep {
        let (direction, arc) = sweep.aim(forward, left);
        return SwingShape {
            forward: direction,
            arc_degrees: arc,
            reach: sweep.reach - crate::SWEEP_BALL_RADIUS,
            radius: crate::SWEEP_BALL_RADIUS,
            rays: (arc / 12.0).ceil() as u32 + 1,
        };
    }
    match &kind.strike {
        Some(strike) => {
            let (direction, distance) = strike.aim(forward, left);
            SwingShape {
                forward: direction,
                arc_degrees: 0.0,
                reach: distance,
                radius: strike.radius,
                rays: 1,
            }
        }
        None => SwingShape {
            forward,
            arc_degrees: kind.attack.arc_degrees,
            reach: kind.attack.reach + 0.3,
            radius: 0.3,
            rays: (kind.attack.arc_degrees / 12.0).ceil() as u32 + 1,
        },
    }
}

/// The wind-up age stored on `entity` this tick (the brain was written just above).
fn brain_age_of(world: &World, entity: Entity) -> u32 {
    world
        .get::<Brain>(entity)
        .map_or(0, |brain| brain.windup_age)
}

/// Notes when each monster's hits land, by the age of its wind-up (authoritative machine), so a
/// script can prove the bite lands at its hit time and not one tick before (`assert.monster_bite`).
pub(crate) fn log_bites(
    mut hits: MessageReader<retreat_gameplay_api::HitApplied>,
    mut brains: Query<&mut Brain>,
) {
    for hit in hits.read() {
        if let Some(attacker) = hit.attacker
            && let Ok(mut brain) = brains.get_mut(attacker)
        {
            let age = brain.windup_age;
            brain.bite_hits.push(age);
        }
    }
}

/// The unit direction to walk this tick towards `goal` along the area's grid (a straight line
/// without a grid or a path); `None` when there.
fn step_towards(
    world: &World,
    brain: &mut Brain,
    area: Option<&str>,
    position: Vec3,
    goal: Vec3,
) -> Option<Vec3> {
    let grid = area.and_then(|area| world.resource::<AreaGrids>().grids.get(area));
    let goal_moved = brain
        .path_goal
        .is_none_or(|old| flat_distance(old, goal) > REPATH_DISTANCE);
    brain.repath_ticks = brain.repath_ticks.saturating_sub(1);
    if goal_moved || brain.repath_ticks == 0 || brain.path.is_empty() {
        let floor = Vec3::new(position.x, goal.y, position.z);
        brain.path = grid
            .and_then(|grid| grid.find_path(floor, goal))
            .unwrap_or_else(|| vec![goal]);
        brain.path_goal = Some(goal);
        brain.repath_ticks = REPATH_TICKS;
    }
    while let Some(next) = brain.path.first() {
        if flat_distance(*next, position) > POINT_REACHED {
            break;
        }
        brain.path.remove(0);
    }
    let next = brain.path.first()?;
    (*next - position).with_y(0.0).try_normalize()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn senses(mode: Mode, target: Option<Vec3>) -> Senses {
        Senses {
            mode,
            timer: 0,
            position: Vec3::ZERO,
            home: Vec3::ZERO,
            target,
            reach: 1.5,
            leash: 10.0,
            windup_ticks: 20,
            recover_ticks: 30,
            notice_ticks: 0,
            keep_distance: None,
            commit_aim: false,
            cooling: false,
            special: None,
        }
    }

    #[test]
    fn it_chases_winds_up_swings_and_recovers() {
        let far = Some(Vec3::new(5.0, 0.0, 0.0));
        let near = Some(Vec3::new(1.0, 0.0, 0.0));
        assert_eq!(decide(senses(Mode::Idle, None)).mode, Mode::Idle);
        let chase = decide(senses(Mode::Idle, far));
        assert_eq!((chase.mode, chase.walk_to), (Mode::Chase, far));
        let windup = decide(senses(Mode::Chase, near));
        assert_eq!(
            (windup.mode, windup.timer, windup.walk_to),
            (Mode::Windup, 20, None)
        );
        let mut late = senses(Mode::Windup, near);
        late.timer = 1;
        let swing = decide(late);
        assert!(swing.swing);
        assert_eq!((swing.mode, swing.timer), (Mode::Recover, 30));
        let mut done = senses(Mode::Recover, near);
        done.timer = 1;
        assert_eq!(decide(done).mode, Mode::Chase);
    }

    #[test]
    fn from_rest_it_notices_first_then_chases() {
        let far = Some(Vec3::new(5.0, 0.0, 0.0));
        let mut first = senses(Mode::Idle, far);
        first.notice_ticks = 38;
        let notice = decide(first);
        assert_eq!(
            (notice.mode, notice.timer, notice.walk_to, notice.face),
            (Mode::Notice, 38, None, far)
        );
        let mut noticing = senses(Mode::Notice, far);
        noticing.timer = 2;
        assert_eq!(decide(noticing).mode, Mode::Notice);
        noticing.timer = 1;
        assert_eq!(decide(noticing).mode, Mode::Chase);
        // The player left while it noticed: back to rest.
        assert_eq!(decide(senses(Mode::Notice, None)).mode, Mode::Idle);
        // A chase already going does not notice again.
        let mut chasing = senses(Mode::Chase, far);
        chasing.notice_ticks = 38;
        assert_eq!(decide(chasing).mode, Mode::Chase);
    }

    #[test]
    fn the_swing_lands_exactly_windup_ticks_after_the_windup_began() {
        let near = Some(Vec3::new(1.0, 0.0, 0.0));
        let mut state = senses(Mode::Chase, near);
        state.windup_ticks = 32;
        let mut ticks_in_windup = 0;
        loop {
            let decision = decide(state);
            if state.mode == Mode::Windup || decision.mode == Mode::Windup {
                ticks_in_windup += u32::from(state.mode == Mode::Windup);
            }
            if decision.swing {
                break;
            }
            state.mode = decision.mode;
            state.timer = decision.timer;
        }
        assert_eq!(ticks_in_windup, 32);
    }

    /// A ranged kind's senses: it spits from `reach` and backs away below `keep`.
    fn ranged_senses(mode: Mode, target: Option<Vec3>, keep: f32) -> Senses {
        Senses {
            reach: 11.0,
            keep_distance: Some(keep),
            commit_aim: true,
            ..senses(mode, target)
        }
    }

    #[test]
    fn a_ranged_monster_spits_from_its_reach_and_backs_away_when_the_player_closes_in() {
        let far = Some(Vec3::new(20.0, 0.0, 0.0));
        let in_range = Some(Vec3::new(8.0, 0.0, 0.0));
        let near_place = Vec3::new(2.0, 0.0, 0.0);
        let too_near = Some(near_place);
        // Beyond its reach it closes in, like any monster.
        assert_eq!(
            decide(ranged_senses(Mode::Idle, far, 4.0)).mode,
            Mode::Chase
        );
        // In its band it winds up where it stands.
        let aim = decide(ranged_senses(Mode::Chase, in_range, 4.0));
        assert_eq!((aim.mode, aim.walk_to), (Mode::Windup, None));
        // Too near: it backs straight away from the player, still facing it.
        let back = decide(ranged_senses(Mode::Chase, too_near, 4.0));
        assert_eq!((back.mode, back.face), (Mode::Back, too_near));
        let to = back.walk_to.expect("it backs away");
        assert!(to.x < 0.0, "away from the player at +x: {to}");
        assert!(
            flat_distance(to, near_place) > 4.0,
            "it backs past its keep_distance: {to}"
        );
        // Backing away with room again, it attacks.
        assert_eq!(
            decide(ranged_senses(Mode::Back, in_range, 4.0)).mode,
            Mode::Windup
        );
        // The player gone, it goes home like any monster.
        assert_eq!(
            decide(ranged_senses(Mode::Back, None, 4.0)).mode,
            Mode::Idle
        );
    }

    #[test]
    fn a_ranged_windup_commits_its_aim_while_a_melee_one_keeps_tracking() {
        let target = Some(Vec3::new(8.0, 0.0, 0.0));
        let mut ranged = ranged_senses(Mode::Windup, target, 4.0);
        ranged.timer = 5;
        assert_eq!(
            decide(ranged).face,
            None,
            "a ranged monster does not turn through its wind-up"
        );
        ranged.timer = 1;
        let release = decide(ranged);
        assert!(release.swing && release.face.is_none(), "{release:?}");
        let mut melee = senses(Mode::Windup, target);
        melee.timer = 5;
        assert_eq!(decide(melee).face, target, "the rat still faces its bite");
    }

    #[test]
    fn a_committed_melee_strike_does_not_turn_through_its_windup_nor_at_the_hit() {
        let target = Some(Vec3::new(1.0, 0.0, 0.0));
        let mut strike = senses(Mode::Windup, target);
        strike.commit_aim = true;
        strike.timer = 5;
        assert_eq!(decide(strike).face, None, "it keeps the aim it began with");
        strike.timer = 1;
        let hit = decide(strike);
        assert!(hit.swing && hit.face.is_none(), "{hit:?}");
        // The wind-up's first tick still faces the target: that is the aim it commits to.
        let mut start = senses(Mode::Chase, target);
        start.commit_aim = true;
        let windup = decide(start);
        assert_eq!((windup.mode, windup.face), (Mode::Windup, target));
    }

    #[test]
    fn beyond_its_leash_it_returns_home_and_heals_there() {
        let mut away = senses(Mode::Chase, Some(Vec3::new(20.0, 0.0, 0.0)));
        away.position = Vec3::new(12.0, 0.0, 0.0);
        let back = decide(away);
        assert_eq!((back.mode, back.walk_to), (Mode::Return, Some(Vec3::ZERO)));
        // Returning ignores players until home.
        let mut returning = senses(Mode::Return, Some(Vec3::new(1.0, 0.0, 0.0)));
        returning.position = Vec3::new(5.0, 0.0, 0.0);
        assert_eq!(decide(returning).mode, Mode::Return);
        let home = decide(senses(Mode::Return, None));
        assert!(home.heal);
        assert_eq!(home.mode, Mode::Idle);
    }

    #[test]
    fn an_area_kind_cooling_down_stands_facing_a_player_in_reach_then_winds_up() {
        let near = Some(Vec3::new(1.0, 0.0, 0.0));
        let mut cooling = senses(Mode::Chase, near);
        cooling.cooling = true;
        let wait = decide(cooling);
        assert_eq!(
            (wait.mode, wait.walk_to, wait.face, wait.swing),
            (Mode::Chase, None, near, false)
        );
        // Out of reach it still closes in while cooling.
        let far = Some(Vec3::new(5.0, 0.0, 0.0));
        let mut closing = senses(Mode::Chase, far);
        closing.cooling = true;
        assert_eq!(decide(closing).walk_to, far);
        // Cooled down: it winds up.
        assert_eq!(decide(senses(Mode::Chase, near)).mode, Mode::Windup);
    }
}
