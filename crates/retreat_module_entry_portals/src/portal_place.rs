//! Where a character can enter a dungeon from: the map's static city portals (`EntryPortalSpots`)
//! and the open gates (the contract's `EntryGate`, from the `gates` module; GDD section 3). Both are
//! the same "city portal" to this module: stand in its reach, channel, arrive at the dungeon's
//! entrance.

use bevy::prelude::*;
use retreat_engine_api::{NetPose, RemoveNetEntity, RetiredEntity};
use retreat_gameplay_api::{EntryGate, EntryPortalSpot, EntryPortalSpots};

/// Every place to enter from that this machine knows: the static spots, then the open gates (named
/// after their entity, at their `NetPose`).
pub(crate) fn entry_places(world: &mut World) -> Vec<EntryPortalSpot> {
    let mut places = world.resource::<EntryPortalSpots>().0.clone();
    let mut query = world.query_filtered::<(&Name, &NetPose, &EntryGate), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut gates: Vec<EntryPortalSpot> = query
        .iter(world)
        .map(|(name, pose, gate)| EntryPortalSpot {
            name: name.to_string(),
            position: pose.translation,
            radius: gate.reach,
            dungeon: gate.dungeon.clone(),
        })
        .collect();
    gates.sort_by(|a, b| a.name.cmp(&b.name));
    places.extend(gates);
    places
}

/// The place to enter from whose reach holds `feet` (the nearest when several do).
pub(crate) fn entry_place_near(world: &mut World, feet: Vec3) -> Option<EntryPortalSpot> {
    EntryPortalSpots(entry_places(world)).near(feet).cloned()
}
