//! Map pieces only where they are needed (scaling plan S1, 2026-12-07; engine contract
//! `MapZone` / `ActiveMapZones`). The engine keeps pieces of inactive zones out of physics and
//! drawing; this module says which pieces belong to which area and which areas are needed.
//!
//! - **Tagging:** every fixed `PhysicsBody` whose centre lies in an area's rectangle gets the
//!   engine's `MapZone` of that area, once, when it appears. Pieces outside every area stay
//!   untagged (always present).
//! - **Where the game is decided** (server, or a machine without a network): the home area (where
//!   logins, deaths and returns arrive), the area of every character (a pending `PhysicsTeleport`
//!   counts as where it is, so an arrival's floor is there in the tick of the teleport), and the
//!   area of every other moving body (monsters of a dungeon with an open gate stand on their floor
//!   while nobody is there). Bodyless things (loot piles, portals, markers) need no floor: a closed
//!   dungeon keeps its chests and portal spots without its pieces.
//! - **A network client:** only the area of its own character; with no character yet (a login or
//!   character screen) the home area. Bodies of other areas are not sent to it (interest), so
//!   nothing it simulates stands there.
//!
//! The rule is [`needed_areas`] (pure, tested in `tests/areas/main.rs`); [`decide_map_zones`]
//! gathers its inputs.

use std::collections::BTreeSet;

use bevy::prelude::*;
use retreat_engine_api::{
    ActiveMapZones, MapZone, NetInputQueue, NetLocalClient, PhysicsBody, PhysicsBodyKind,
    PhysicsTeleport, RetiredEntity,
};
use retreat_gameplay_api::{
    CharacterSize, InArea, MapAreas, PlayerId, SoloPlayer, local_player_id,
};

use crate::area_for;

/// Whose view decides the needed areas.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ZoneRole {
    /// The server, or a machine without a network: every character and moving thing counts.
    Authority,
    /// A network client: only its own character counts.
    Client,
}

/// The areas this machine needs. Pure.
///
/// - `home`: the home area's id, if the map has one.
/// - `own_character`: the area of this machine's own character (a client's), if it has one.
/// - `characters`: the area of every character (used by the authority).
/// - `moving`: the area of every other moving body (used by the authority).
pub fn needed_areas<'a>(
    role: ZoneRole,
    home: Option<&'a str>,
    own_character: Option<&'a str>,
    characters: impl IntoIterator<Item = &'a str>,
    moving: impl IntoIterator<Item = &'a str>,
) -> BTreeSet<String> {
    let mut needed = BTreeSet::new();
    match role {
        ZoneRole::Authority => {
            needed.extend(home.map(str::to_string));
            needed.extend(characters.into_iter().map(str::to_string));
            needed.extend(moving.into_iter().map(str::to_string));
        }
        ZoneRole::Client => {
            needed.extend(own_character.or(home).map(str::to_string));
        }
    }
    needed
}

/// A body that appeared and has no zone yet.
type NewPiece = (Entity, &'static PhysicsBody, &'static Transform);

/// Tags every new fixed body inside an area with that area's zone (see the module docs).
pub(crate) fn tag_map_pieces(
    areas: Res<MapAreas>,
    mut commands: Commands,
    new_pieces: Query<NewPiece, (Added<PhysicsBody>, Without<MapZone>)>,
) {
    if areas.0.is_empty() {
        return;
    }
    for (entity, body, transform) in &new_pieces {
        if body.kind != PhysicsBodyKind::Fixed {
            continue;
        }
        if let Some(area) = areas.at(transform.translation) {
            commands.entity(entity).insert(MapZone(area.id.0.clone()));
        }
    }
}

/// What a character contributes: its area by the module's own rule (a pending teleport counts).
type CharacterPlace = (
    &'static PlayerId,
    &'static Transform,
    Option<&'static PhysicsTeleport>,
    Option<&'static InArea>,
);

/// What another body contributes where the game is decided (only moving ones count).
type BodyPlace = (
    &'static Transform,
    &'static PhysicsBody,
    Option<&'static PhysicsTeleport>,
);

/// The resources [`decide_map_zones`] reads.
#[derive(bevy::ecs::system::SystemParam)]
pub(crate) struct ZoneInputs<'w> {
    areas: Res<'w, MapAreas>,
    size: Res<'w, CharacterSize>,
    queue: Res<'w, NetInputQueue>,
    local_client: Res<'w, NetLocalClient>,
    solo: Res<'w, SoloPlayer>,
}

/// Sets `ActiveMapZones` from [`needed_areas`] (only when it changes).
pub(crate) fn decide_map_zones(
    inputs: ZoneInputs,
    mut active: ResMut<ActiveMapZones>,
    characters: Query<CharacterPlace, Without<RetiredEntity>>,
    bodies: Query<BodyPlace, (Without<PlayerId>, Without<RetiredEntity>)>,
) {
    let areas = &*inputs.areas;
    if areas.0.is_empty() {
        return;
    }
    // A machine that does not accept network input decides the game (`is_authority`).
    let role = if inputs.queue.accepting {
        ZoneRole::Client
    } else {
        ZoneRole::Authority
    };
    let own_player = local_player_id(*inputs.local_client, *inputs.solo);
    let mut own_character: Option<&str> = None;
    let mut characters_in: Vec<&str> = Vec::new();
    for (player, transform, teleport, in_area) in &characters {
        let center = teleport.map_or(transform.translation, |teleport| teleport.0);
        let had = in_area.map(|area| &area.0);
        let Some(area) = area_for(areas, inputs.size.feet(center), had) else {
            continue;
        };
        if Some(*player) == own_player {
            own_character = Some(area.id.0.as_str());
        }
        characters_in.push(area.id.0.as_str());
    }
    let mut moving: Vec<&str> = Vec::new();
    if role == ZoneRole::Authority {
        for (transform, body, teleport) in &bodies {
            if body.kind == PhysicsBodyKind::Fixed {
                continue;
            }
            let place = teleport.map_or(transform.translation, |teleport| teleport.0);
            if let Some(area) = areas.at(place) {
                moving.push(area.id.0.as_str());
            }
        }
    }
    let needed = needed_areas(
        role,
        areas.home().map(|area| area.id.0.as_str()),
        own_character,
        characters_in,
        moving,
    );
    active.set_if_neq(ActiveMapZones::Only(needed));
}
