//! A monster's life: appearing at its spot, dying (experience and loot) and coming back.

use std::collections::BTreeMap;

use bevy::ecs::system::SystemState;
use bevy::prelude::*;
use retreat_engine_api::{
    CharacterStepping, Intangible, NetServerDriven, PhysicsBody, PhysicsVelocitySet,
    RemoveNetEntity, RemovePhysicsBody, RetiredEntity, SimulationRng, SimulationSeed,
};
use retreat_gameplay_api::{
    BossDefeated, CharacterSize, ClosedDungeons, CombatFaction, CombatantDied, DungeonReset,
    GridItemCatalog, Health, HitApplied, LookAngles, LootLook, LootPile, LootTables, MapAreas,
    MonsterSpot, MonsterSpots, PlayerId, SimulationDice, XpAwarded, XpSource, is_authority,
    roll_loot, spawn_loot_pile, ticks_from_seconds,
};

use crate::brain::{Brain, Mode};
use crate::{Monster, MonstersConfig};

/// One spot's monster (authoritative machine only).
#[derive(Debug, Clone, Default, PartialEq)]
pub(crate) struct SpotLife {
    /// Lives so far (names and drops are numbered by it).
    pub lives: u32,
    /// The living monster's entity name.
    pub alive: Option<String>,
    /// Ticks until the next one appears.
    pub respawn_ticks: u32,
    /// A defeated boss: nothing appears until its dungeon is reset (`DungeonReset`), whatever
    /// `respawn_ticks` says.
    pub waits_for_reset: bool,
}

/// Every spot's monster, by spot name.
#[derive(Resource, Debug, Clone, Default)]
pub(crate) struct SpotLives(pub BTreeMap<String, SpotLife>);

/// On a monster (authoritative machine only): how many times stronger than its kind it is (its
/// area's tier, [`crate::tier_strength`]).
#[derive(Component, Debug, Clone, Copy, PartialEq)]
pub(crate) struct Strength(pub f32);

/// The strength of a monster living at `feet` (its area's tier; outside every area: 1).
fn strength_at(world: &World, feet: Vec3) -> f32 {
    let tier = world
        .resource::<MapAreas>()
        .at(feet)
        .map_or(1, |area| area.rules.tier);
    crate::tier_strength(world.resource::<MonstersConfig>().strength_per_tier, tier)
}

/// On a dead monster (authoritative machine only): ticks its body stays (its death clip plays on
/// every machine) before it goes.
#[derive(Component, Debug, Clone, Copy, PartialEq)]
pub(crate) struct Dying(pub u32);

/// On a drop (server only): ticks until it goes.
#[derive(Component, Debug, Clone, Copy, PartialEq)]
pub(crate) struct DropAge(pub u32);

/// The entity name of a spot's monster in its `life`-th life.
pub fn monster_entity_name(spot: &str, life: u32) -> String {
    format!("monster_{spot}_{life}")
}

/// Spots whose monster is due appear now (authoritative machine).
pub(crate) fn spawn_due(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let spots = world.resource::<MonsterSpots>().0.clone();
    let areas = world.resource::<MapAreas>().clone();
    let closed = world.resource::<ClosedDungeons>().clone();
    for spot in spots {
        // A dungeon no gate leads to holds no monster (its spot waits, its timer unchanged).
        if areas
            .at(spot.feet)
            .is_some_and(|area| closed.is_closed(&area.id))
        {
            continue;
        }
        let mut life = world
            .resource::<SpotLives>()
            .0
            .get(&spot.name)
            .cloned()
            .unwrap_or_default();
        if life.alive.is_some() || life.waits_for_reset {
            continue;
        }
        if life.respawn_ticks > 0 {
            life.respawn_ticks -= 1;
        } else if let Some(name) = spawn_monster(world, &spot, life.lives + 1) {
            life.lives += 1;
            life.alive = Some(name);
        } else {
            // Unknown kind: try again in a minute (the error says why).
            life.respawn_ticks = 64 * 60;
        }
        world
            .resource_mut::<SpotLives>()
            .0
            .insert(spot.name.clone(), life);
    }
}

fn spawn_monster(world: &mut World, spot: &MonsterSpot, life: u32) -> Option<String> {
    let Some(kind) = world.resource::<MonstersConfig>().kind(&spot.kind).cloned() else {
        error!(
            "monsters: spot `{}` names kind `{}`, which MonstersConfig::kinds does not have",
            spot.name, spot.kind
        );
        return None;
    };
    let size = kind.body(*world.resource::<CharacterSize>());
    let strength = strength_at(world, spot.feet);
    let name = monster_entity_name(&spot.name, life);
    let center = size.center(spot.feet);
    world.spawn((
        Name::new(name.clone()),
        PhysicsBody::character(size.capsule_half_height(), size.radius),
        Transform::from_translation(center),
        CharacterStepping {
            max_step_height: 0.35,
            max_slope_degrees: 45.0,
        },
        LookAngles {
            yaw: spot.yaw,
            pitch: 0.0,
        },
        Health::full(crate::scaled(kind.health, strength)),
        Strength(strength),
        CombatFaction::Monster,
        NetServerDriven,
        Monster {
            kind: kind.id.clone(),
            spot: spot.name.clone(),
            mode: Mode::Idle,
            swings: 0,
            hurts: 0,
            chitters: 0,
            specials: 0,
            special: 0,
        },
        Brain {
            home: center,
            ..default()
        },
    ));
    Some(name)
}

/// On a monster (authoritative machine only): the damage each attacker (by entity name) dealt to
/// it in this life since it last went home and healed.
#[derive(Component, Debug, Clone, Default, PartialEq)]
pub(crate) struct DamageTally(pub BTreeMap<String, u32>);

/// Splits `xp` among `dealt` (who, damage) by damage (decided with the user 2026-11-28): each gets
/// its share rounded down; what rounding leaves goes to the one who dealt the most (ties: the first
/// name). Nobody with damage: nothing. Pure.
pub fn split_xp(xp: u32, dealt: &BTreeMap<String, u32>) -> Vec<(String, u32)> {
    let total: u64 = dealt.values().map(|damage| u64::from(*damage)).sum();
    if total == 0 || xp == 0 {
        return Vec::new();
    }
    let mut shares: Vec<(String, u32)> = dealt
        .iter()
        .filter(|(_, damage)| **damage > 0)
        .map(|(who, damage)| {
            (
                who.clone(),
                (u64::from(xp) * u64::from(*damage) / total) as u32,
            )
        })
        .collect();
    let given: u32 = shares.iter().map(|(_, share)| share).sum();
    let top = dealt
        .iter()
        .max_by(|a, b| a.1.cmp(b.1).then_with(|| b.0.cmp(a.0)))
        .map(|(who, _)| who.clone());
    if let Some(top) = top
        && let Some(entry) = shares.iter_mut().find(|(who, _)| *who == top)
    {
        entry.1 += xp - given;
    }
    shares
}

/// A dead monster gives its experience (split by damage) and loot, leaves, and its spot starts
/// waiting. Every hit of the tick is counted first, so the killing blow counts too.
pub(crate) fn reward_deaths(
    world: &mut World,
    messages: &mut SystemState<(MessageReader<HitApplied>, MessageReader<CombatantDied>)>,
) {
    let (hits, died): (Vec<HitApplied>, Vec<CombatantDied>) = {
        let (mut hits, mut deaths) = messages
            .get_mut(world)
            .expect("the hit and death messages are registered");
        (
            hits.read().copied().collect(),
            deaths.read().copied().collect(),
        )
    };
    if !is_authority(world) {
        return;
    }
    // A hit that took points and did not kill raises the monster's hurt count (its cry).
    for hit in &hits {
        let dies = died.iter().any(|death| death.victim == hit.target);
        if hit.amount == 0 || hit.blocked || hit.remaining == 0 || dies {
            continue;
        }
        if let Some(mut monster) = world.get_mut::<Monster>(hit.target) {
            monster.hurts += 1;
        }
    }
    for hit in hits {
        let (Some(attacker), true) = (hit.attacker, hit.amount > 0) else {
            continue;
        };
        if world.get::<Monster>(hit.target).is_none() || world.get::<PlayerId>(attacker).is_none() {
            continue;
        }
        let Some(name) = world.get::<Name>(attacker).map(|name| name.to_string()) else {
            continue;
        };
        let mut tally = world
            .get::<DamageTally>(hit.target)
            .cloned()
            .unwrap_or_default();
        *tally.0.entry(name).or_default() += hit.amount;
        world.entity_mut(hit.target).insert(tally);
    }
    let config = world.resource::<MonstersConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    for death in died {
        if death.faction != CombatFaction::Monster {
            continue;
        }
        let Some(monster) = world.get::<Monster>(death.victim).cloned() else {
            continue;
        };
        let Some(kind) = config.kind(&monster.kind).cloned() else {
            continue;
        };
        let tally = world
            .get::<DamageTally>(death.victim)
            .cloned()
            .unwrap_or_default();
        let strength = world
            .get::<Strength>(death.victim)
            .map_or(1.0, |strength| strength.0);
        for (who, amount) in split_xp(crate::scaled(kind.xp, strength), &tally.0) {
            if let Some(body) = retreat_combat_kit::named(world, &who)
                && amount > 0
            {
                world.write_message(XpAwarded {
                    body,
                    amount,
                    source: XpSource::Monster,
                });
            }
        }
        let life = world
            .resource::<SpotLives>()
            .0
            .get(&monster.spot)
            .map_or(0, |life| life.lives);
        if let Some(table_id) = &kind.loot_table {
            drop_loot(
                world,
                &config,
                &kind,
                table_id,
                &monster.spot,
                life,
                death.position,
            );
        }
        // The body stays for its death clip: still, and nothing bumps into it.
        world
            .entity_mut(death.victim)
            .insert((
                Dying(ticks_from_seconds(kind.death_seconds, timestep)),
                Intangible,
                PhysicsVelocitySet(Vec3::ZERO),
            ))
            .remove::<Brain>();
        if kind.boss {
            let feet = kind
                .body(*world.resource::<CharacterSize>())
                .feet(death.position);
            let area = world
                .resource::<MapAreas>()
                .at(feet)
                .map(|area| area.id.clone());
            match area {
                Some(area) => {
                    world.write_message(BossDefeated { area, feet });
                }
                None => error!(
                    "monsters: boss `{}` died outside every area; its dungeon cannot be cleared",
                    monster.spot
                ),
            }
        }
        if let Some(spot) = world.resource_mut::<SpotLives>().0.get_mut(&monster.spot) {
            spot.alive = None;
            spot.waits_for_reset = kind.boss;
            spot.respawn_ticks = ticks_from_seconds(kind.respawn_seconds, timestep);
        }
    }
}

/// The derived RNG stream every monster drop is rolled from (`SimulationSeed::stream`, keyed by
/// [`drop_stream_key`]; decided 2026-12-07): a drop depends only on the seed, the spot and the
/// life, never on how many numbers other systems drew from the shared `SimulationRng` first (on a
/// slow browser page extraction portals rolled more often before a kill, and the giant rat's drop
/// changed with the page's frame rate).
pub const DROP_STREAM: &str = "monsters.drop";

/// The key of one monster's drop in [`DROP_STREAM`]: its spot and its life (`den/1`).
pub fn drop_stream_key(spot: &str, life: u32) -> String {
    format!("{spot}/{life}")
}

fn drop_loot(
    world: &mut World,
    config: &MonstersConfig,
    kind: &crate::MonsterKind,
    table_id: &str,
    spot: &str,
    life: u32,
    center: Vec3,
) {
    let tables = world.resource::<LootTables>().clone();
    let Some(table) = tables.table(table_id).cloned() else {
        error!(
            "monsters: kind `{}` names unknown loot table `{table_id}`",
            kind.id
        );
        return;
    };
    let catalog = world.resource::<GridItemCatalog>().clone();
    let Some(seed) = world.get_resource::<SimulationSeed>().copied() else {
        error!(
            "monsters: no `SimulationSeed` resource, so `{spot}` drops nothing; the engine's \
             RetreatCommandsPlugin inserts it, a test app inserts it next to `SimulationRng`"
        );
        return;
    };
    let mut rng = SimulationRng(seed.stream(DROP_STREAM, &drop_stream_key(spot, life)));
    let items = roll_loot(
        &catalog,
        &tables,
        &table,
        kind.item_level,
        &mut SimulationDice(&mut rng),
    );
    if items.is_empty() {
        return;
    }
    let feet = kind.body(*world.resource::<CharacterSize>()).feet(center);
    let pile = spawn_loot_pile(
        world,
        &format!("drop_{spot}_{life}"),
        &format!("{}'s loot", kind.name),
        LootLook::Drop,
        config.drop_reach,
        feet + Vec3::Y * 0.3,
        items,
    );
    let timestep = world.resource::<Time<Fixed>>().timestep();
    world
        .entity_mut(pile)
        .insert(DropAge(ticks_from_seconds(config.drop_seconds, timestep)));
}

/// A dead monster's body goes once its death clip has played (authoritative machine).
pub(crate) fn remove_dead(
    mut bodies: Query<(Entity, &mut Dying), Without<RemovePhysicsBody>>,
    mut commands: Commands,
) {
    for (entity, mut dying) in &mut bodies {
        if dying.0 == 0 {
            commands.entity(entity).insert(RemovePhysicsBody);
        } else {
            dying.0 -= 1;
        }
    }
}

type LiveDrops = (Without<RetiredEntity>, Without<RemoveNetEntity>);

/// Drops go when emptied (and closed) or when old (authoritative machine).
pub(crate) fn age_drops(
    mut drops: Query<(Entity, &mut DropAge, &LootPile), LiveDrops>,
    mut commands: Commands,
) {
    for (entity, mut age, pile) in &mut drops {
        age.0 = age.0.saturating_sub(1);
        let emptied = pile.items == 0 && pile.opened_by.is_none();
        if emptied || age.0 == 0 {
            commands.entity(entity).insert(RemoveNetEntity);
        }
    }
}

/// A dungeon starts over (the contract's `DungeonReset`, where the game is decided): its monsters
/// leave, its drops go, and every spot in it has a fresh monster in the next tick.
pub(crate) fn reset_dungeons(
    world: &mut World,
    reader: &mut SystemState<MessageReader<DungeonReset>>,
) {
    let resets: Vec<DungeonReset> = reader
        .get_mut(world)
        .expect("the reset messages are registered")
        .read()
        .cloned()
        .collect();
    if !is_authority(world) || resets.is_empty() {
        return;
    }
    let areas = world.resource::<MapAreas>().clone();
    let in_reset = |at: Vec3| {
        areas
            .at(at)
            .is_some_and(|area| resets.iter().any(|reset| reset.area == area.id))
    };
    let spots: Vec<MonsterSpot> = world.resource::<MonsterSpots>().0.clone();
    for spot in spots.iter().filter(|spot| in_reset(spot.feet)) {
        let alive = world
            .resource::<SpotLives>()
            .0
            .get(&spot.name)
            .and_then(|life| life.alive.clone());
        if let Some(name) = alive
            && let Some(body) = retreat_combat_kit::named(world, &name)
        {
            world
                .entity_mut(body)
                .insert(RemovePhysicsBody)
                .remove::<Brain>();
        }
        if let Some(life) = world.resource_mut::<SpotLives>().0.get_mut(&spot.name) {
            life.alive = None;
            life.respawn_ticks = 0;
            life.waits_for_reset = false;
        }
    }
    let mut query = world
        .query_filtered::<(Entity, &retreat_engine_api::NetPose), (With<DropAge>, LiveDrops)>();
    let drops: Vec<Entity> = query
        .iter(world)
        .filter(|(_, pose)| in_reset(pose.translation))
        .map(|(entity, _)| entity)
        .collect();
    for drop in drops {
        world.entity_mut(drop).insert(RemoveNetEntity);
    }
}
