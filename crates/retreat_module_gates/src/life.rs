//! A gate's life where the game is decided: appearing, counting down, being cleared and closing.

use bevy::ecs::system::SystemState;
use bevy::prelude::*;
use retreat_engine_api::{NetPose, NetZoneWide, RemoveNetEntity, RetiredEntity, SimulationRng};
use retreat_gameplay_api::{
    Announcement, AreaId, BossDefeated, ClosedDungeons, DungeonReset, EntryGate, GateRank, InArea,
    MapAreas, PlayerId, city_arrival, is_authority, send_character_to, ticks_from_seconds,
};

use crate::{GateSlot, GateSpot, GatesConfig, shown_rank};

/// On a gate (where the game is decided only, never sent): its secrets and its clock.
#[derive(Component, Debug, Clone, PartialEq)]
pub struct GateLife {
    pub dungeon: AreaId,
    pub spot: String,
    pub true_rank: GateRank,
    /// Ticks until it closes.
    pub ticks_left: u32,
}

/// On a "boss defeated" announcement (where the game is decided): ticks it has left.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct GateAnnouncement {
    pub ticks_left: u32,
}

/// The spawn clock (where the game is decided).
#[derive(Resource, Debug, Default)]
pub(crate) struct GateClock {
    /// The first gate was handled (the clock runs from then on).
    pub started: bool,
    /// Ticks since the last spawn check.
    pub ticks: u64,
    /// Gates opened so far (numbers their names).
    pub opened: u64,
    /// Announcements made so far (numbers their names).
    pub announced: u64,
}

/// The entity name of the `number`-th gate: `gate_<number>`.
pub fn gate_entity_name(number: u64) -> String {
    format!("gate_{number}")
}

/// Open gates: entity and its life, in name order.
pub(crate) fn open_gates(world: &mut World) -> Vec<(Entity, GateLife)> {
    let mut query = world.query_filtered::<(Entity, &Name, &GateLife), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut found: Vec<(String, Entity, GateLife)> = query
        .iter(world)
        .map(|(entity, name, life)| (name.to_string(), entity, life.clone()))
        .collect();
    found.sort_by(|a, b| a.0.cmp(&b.0));
    found
        .into_iter()
        .map(|(_, entity, life)| (entity, life))
        .collect()
}

/// Opens a gate at `spot` into `slot`, showing `shown` (where the game is decided). Errors name what
/// to fix.
pub(crate) fn open_gate(
    world: &mut World,
    slot: &GateSlot,
    spot: &GateSpot,
    shown: GateRank,
) -> Result<(), String> {
    if world.resource::<MapAreas>().get(&slot.dungeon.0).is_none() {
        return Err(format!(
            "gate slot `{}` is not an area of the loaded map; add the area or remove the slot",
            slot.dungeon.0
        ));
    }
    let open = open_gates(world);
    if open.iter().any(|(_, life)| life.dungeon == slot.dungeon) {
        return Err(format!("a gate into `{}` is already open", slot.dungeon.0));
    }
    if open.iter().any(|(_, life)| life.spot == spot.name) {
        return Err(format!("a gate already stands at spot `{}`", spot.name));
    }
    let config = world.resource::<GatesConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let number = {
        let mut clock = world.resource_mut::<GateClock>();
        clock.opened += 1;
        clock.opened
    };
    world.spawn((
        Name::new(gate_entity_name(number)),
        NetPose::at(spot.feet),
        Transform::from_translation(spot.feet),
        EntryGate {
            dungeon: slot.dungeon.clone(),
            shown_rank: shown,
            reach: config.reach,
            cleared: false,
        },
        GateLife {
            dungeon: slot.dungeon.clone(),
            spot: spot.name.clone(),
            true_rank: slot.rank,
            ticks_left: ticks_from_seconds(config.lifetime_seconds, timestep).max(1),
        },
    ));
    Ok(())
}

/// Closes `gate`: everyone in its dungeon goes to the city with what they carry, the gate leaves
/// and the dungeon is reset (where the game is decided).
pub(crate) fn close_gate(world: &mut World, gate: Entity, dungeon: &AreaId) {
    let mut query =
        world.query_filtered::<(Entity, &InArea), (With<PlayerId>, Without<RetiredEntity>)>();
    let inside: Vec<Entity> = query
        .iter(world)
        .filter(|(_, area)| area.0 == *dungeon)
        .map(|(entity, _)| entity)
        .collect();
    for body in inside {
        match city_arrival(world, Some(body)) {
            Some(place) => send_character_to(world, body, place),
            None => error!("gates: the map has no home area spawn point to send characters to"),
        }
    }
    world.entity_mut(gate).insert(RemoveNetEntity);
    world.write_message(DungeonReset {
        area: dungeon.clone(),
    });
}

/// Every tick (in `GameplaySystems::Act`): the first gate, the spawn clock, and gates counting down
/// and closing.
pub(crate) fn run_gates(world: &mut World) {
    if !is_authority(world) || world.resource::<MapAreas>().0.is_empty() {
        return;
    }
    let config = world.resource::<GatesConfig>().clone();
    if !world.resource::<GateClock>().started {
        world.resource_mut::<GateClock>().started = true;
        if let Some((dungeon, spot)) = &config.first_gate {
            let slot = config.slot(dungeon).expect("checked by problems()").clone();
            let spot = config.spot(spot).expect("checked by problems()").clone();
            if let Err(problem) = open_gate(world, &slot, &spot, slot.rank) {
                error!("gates: the first gate did not open: {problem}");
            }
        }
    }
    for (entity, mut life) in open_gates(world) {
        if life.ticks_left <= 1 {
            close_gate(world, entity, &life.dungeon);
        } else {
            life.ticks_left -= 1;
            world.entity_mut(entity).insert(life);
        }
    }
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let every = u64::from(ticks_from_seconds(config.spawn_every_seconds, timestep).max(1));
    let due = {
        let mut clock = world.resource_mut::<GateClock>();
        clock.ticks += 1;
        clock.ticks >= every
    };
    if due {
        world.resource_mut::<GateClock>().ticks = 0;
        spawn_one(world, &config);
    }
}

/// One spawn check: a random free slot behind a random free spot, misjudged by chance.
pub(crate) fn spawn_one(world: &mut World, config: &GatesConfig) {
    let open = open_gates(world);
    let areas = world.resource::<MapAreas>().clone();
    let free_slots: Vec<&GateSlot> = config
        .slots
        .iter()
        .filter(|slot| areas.get(&slot.dungeon.0).is_some())
        .filter(|slot| !open.iter().any(|(_, life)| life.dungeon == slot.dungeon))
        .collect();
    let free_spots: Vec<&GateSpot> = config
        .spots
        .iter()
        .filter(|spot| !open.iter().any(|(_, life)| life.spot == spot.name))
        .collect();
    if free_slots.is_empty() || free_spots.is_empty() {
        return;
    }
    let (slot, spot, misjudged) = {
        let mut rng = world.resource_mut::<SimulationRng>();
        let slot = free_slots[(rng.0.next_u64() % free_slots.len() as u64) as usize].clone();
        let spot = free_spots[(rng.0.next_u64() % free_spots.len() as u64) as usize].clone();
        let misjudged = config.misjudge_one_in > 0
            && rng
                .0
                .next_u64()
                .is_multiple_of(u64::from(config.misjudge_one_in));
        (slot, spot, misjudged)
    };
    let shown = shown_rank(slot.rank, misjudged);
    if let Err(problem) = open_gate(world, &slot, &spot, shown) {
        error!("gates: {problem}");
    }
}

/// A boss died (in `GameplaySystems::Drops`): the gate into its dungeon is cleared, closes soon,
/// and everyone in the dungeon is told.
pub(crate) fn clear_on_boss(
    world: &mut World,
    reader: &mut SystemState<MessageReader<BossDefeated>>,
) {
    let defeats: Vec<BossDefeated> = reader
        .get_mut(world)
        .expect("the boss messages are registered")
        .read()
        .cloned()
        .collect();
    if !is_authority(world) {
        return;
    }
    let config = world.resource::<GatesConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let after_clear = ticks_from_seconds(config.close_after_clear_seconds, timestep).max(1);
    for defeat in defeats {
        for (entity, mut life) in open_gates(world) {
            let Some(mut gate) = world.get::<EntryGate>(entity).cloned() else {
                continue;
            };
            if life.dungeon != defeat.area || gate.cleared {
                continue;
            }
            gate.cleared = true;
            life.ticks_left = life.ticks_left.min(after_clear);
            world.entity_mut(entity).insert((gate, life));
            announce_clear(world, &config, defeat.feet);
        }
    }
}

/// "Boss defeated", shown to everyone in the dungeon (short: it must fit the HUD's text box).
fn announce_clear(world: &mut World, config: &GatesConfig, feet: Vec3) {
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let lifetime = ticks_from_seconds(config.announcement_seconds, timestep).max(1);
    let minutes = (config.close_after_clear_seconds / 60.0).ceil().max(1.0) as u32;
    let number = {
        let mut clock = world.resource_mut::<GateClock>();
        clock.announced += 1;
        clock.announced
    };
    world.spawn((
        Name::new(format!("gate_clear_{number}")),
        NetPose::at(feet),
        Transform::from_translation(feet),
        NetZoneWide,
        Announcement::new(clear_text(minutes), lifetime),
        GateAnnouncement {
            ticks_left: lifetime,
        },
    ));
}

/// The clear announcement's text. Pure.
pub fn clear_text(minutes: u32) -> String {
    format!("Boss down: gate closes in {minutes} min")
}

/// "Boss defeated" announcements count down and go (where the game is decided).
pub(crate) fn age_announcements(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let mut query = world.query_filtered::<(Entity, &GateAnnouncement, &Announcement), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let found: Vec<(Entity, GateAnnouncement, Announcement)> = query
        .iter(world)
        .map(|(entity, age, announcement)| (entity, *age, announcement.clone()))
        .collect();
    for (entity, age, mut announcement) in found {
        if age.ticks_left <= 1 {
            world.entity_mut(entity).insert(RemoveNetEntity);
            continue;
        }
        let ticks_left = age.ticks_left - 1;
        announcement.ticks_left = ticks_left;
        world
            .entity_mut(entity)
            .insert((GateAnnouncement { ticks_left }, announcement));
    }
}

/// The slots with no open gate, for the other modules (the contract's `ClosedDungeons`; in
/// `GameplaySystems::Drops`, after every gate opened or closed this tick).
pub(crate) fn publish_closed_dungeons(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let open: Vec<AreaId> = open_gates(world)
        .into_iter()
        .map(|(_, life)| life.dungeon)
        .collect();
    let closed = closed_slots(&world.resource::<GatesConfig>().slots, &open);
    if world.resource::<ClosedDungeons>().0 != closed {
        world.resource_mut::<ClosedDungeons>().0 = closed;
    }
}

/// Every slot's dungeon that is not in `open`. Pure.
pub fn closed_slots(slots: &[GateSlot], open: &[AreaId]) -> std::collections::BTreeSet<AreaId> {
    slots
        .iter()
        .map(|slot| slot.dungeon.clone())
        .filter(|dungeon| !open.contains(dungeon))
        .collect()
}
