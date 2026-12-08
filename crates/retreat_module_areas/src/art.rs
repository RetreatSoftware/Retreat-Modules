//! Art of an area only where it is needed (scaling plan S2, 2026-12-07; engine art zones,
//! `WantedArtZones` / `RequiredArtZones`; on with `AreasConfig::stream_area_art`). An art zone's id
//! is the area's id; the game registers each area's art with the engine.
//!
//! - **Wanted** (placed, loading in the background): the area of this machine's own character (the
//!   home area without one: the login and character screens show the city) and the destination of
//!   every door within [`crate::AreasConfig::art_preload_radius`] of its feet: an open gate
//!   (`EntryGate`, its dungeon), a static entry portal (`EntryPortalSpots`, its dungeon), a dungeon's
//!   entrance and an extraction spot (both lead home). So the destination usually loads while the
//!   player walks to the door, and the art of the place left behind is freed once the player walks
//!   away from the way back.
//! - **Required** (the player waits under the engine's loading screen until it is drawn): the own
//!   character's area, only when there is an own character. A login screen never waits.
//!
//! Every machine decides for itself: the art is looks, never shared state. A machine with no own
//! character (a server) wants the home area only, and the engine places nothing where nothing is
//! drawn. The rule is [`wanted_art_areas`] (pure, tested in `tests/areas/main.rs`);
//! [`decide_art_zones`] gathers its inputs.

use std::collections::BTreeSet;

use bevy::prelude::*;
use retreat_engine_api::{NetLocalClient, RequiredArtZones, WantedArtZones};
use retreat_gameplay_api::{
    CharacterSize, DungeonEntrances, EntryGate, EntryPortalSpots, ExtractionSpots, InArea,
    MapAreas, PlayerId, SoloPlayer, local_player_id,
};

use crate::{AreasConfig, area_for};

/// A door and the area it leads to: where it stands (feet height) and the destination area's id.
#[derive(Debug, Clone, PartialEq)]
pub struct ArtDoor {
    pub position: Vec3,
    pub leads_to: String,
}

/// The art areas this machine wants and requires.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct ArtAreas {
    pub wanted: BTreeSet<String>,
    pub required: BTreeSet<String>,
}

/// The rule of the module docs. Pure.
///
/// - `home`: the home area's id, if the map has one.
/// - `own`: this machine's own character: its area and feet, if it has one.
/// - `doors`: every door of the map (its place and the area it leads to).
/// - `radius`: how near a door the feet must be for its destination to load (metres, on the ground).
pub fn wanted_art_areas(
    home: Option<&str>,
    own: Option<(&str, Vec3)>,
    doors: &[ArtDoor],
    radius: f32,
) -> ArtAreas {
    let mut art = ArtAreas::default();
    let Some((area, feet)) = own else {
        art.wanted.extend(home.map(str::to_string));
        return art;
    };
    art.wanted.insert(area.to_string());
    art.required.insert(area.to_string());
    for door in doors {
        if door.position.xz().distance(feet.xz()) <= radius {
            art.wanted.insert(door.leads_to.clone());
        }
    }
    art
}

/// The map's resources [`decide_art_zones`] reads.
#[derive(bevy::ecs::system::SystemParam)]
pub(crate) struct ArtInputs<'w> {
    config: Res<'w, AreasConfig>,
    areas: Res<'w, MapAreas>,
    size: Res<'w, CharacterSize>,
    local_client: Res<'w, NetLocalClient>,
    solo: Res<'w, SoloPlayer>,
    portals: Option<Res<'w, EntryPortalSpots>>,
    entrances: Option<Res<'w, DungeonEntrances>>,
    extractions: Option<Res<'w, ExtractionSpots>>,
}

/// Every door of the map with the area it leads to.
fn doors(inputs: &ArtInputs, gates: &Query<(&Transform, &EntryGate)>) -> Vec<ArtDoor> {
    let mut doors: Vec<ArtDoor> = gates
        .iter()
        .map(|(transform, gate)| ArtDoor {
            position: transform.translation,
            leads_to: gate.dungeon.0.clone(),
        })
        .collect();
    if let Some(portals) = &inputs.portals {
        doors.extend(portals.0.iter().map(|spot| ArtDoor {
            position: spot.position,
            leads_to: spot.dungeon.0.clone(),
        }));
    }
    let Some(home) = inputs.areas.home().map(|area| area.id.0.clone()) else {
        return doors;
    };
    if let Some(entrances) = &inputs.entrances {
        doors.extend(entrances.0.iter().map(|entrance| ArtDoor {
            position: entrance.feet,
            leads_to: home.clone(),
        }));
    }
    if let Some(extractions) = &inputs.extractions {
        doors.extend(extractions.0.iter().map(|spot| ArtDoor {
            position: spot.feet,
            leads_to: home.clone(),
        }));
    }
    doors
}

/// Sets the engine's `WantedArtZones` and `RequiredArtZones` from [`wanted_art_areas`] (only when
/// they change).
pub(crate) fn decide_art_zones(
    inputs: ArtInputs,
    mut wanted: ResMut<WantedArtZones>,
    mut required: ResMut<RequiredArtZones>,
    characters: Query<(&PlayerId, &Transform, Option<&InArea>)>,
    gates: Query<(&Transform, &EntryGate)>,
) {
    let areas = &*inputs.areas;
    if areas.0.is_empty() {
        return;
    }
    let own_player = local_player_id(*inputs.local_client, *inputs.solo);
    let own = own_player.and_then(|own_player| {
        characters
            .iter()
            .find(|(player, ..)| **player == own_player)
            .and_then(|(_, transform, in_area)| {
                let feet = inputs.size.feet(transform.translation);
                let area = area_for(areas, feet, in_area.map(|area| &area.0))?;
                Some((area.id.0.as_str(), feet))
            })
    });
    let art = wanted_art_areas(
        areas.home().map(|area| area.id.0.as_str()),
        own,
        &doors(&inputs, &gates),
        inputs.config.art_preload_radius,
    );
    wanted.set_if_neq(WantedArtZones::Only(art.wanted));
    required.set_if_neq(RequiredArtZones(art.required));
}
