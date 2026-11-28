//! Where players may appear.

use bevy::prelude::*;

/// A place a character may appear.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SpawnPoint {
    /// Where the character's feet go, in metres, Y up.
    pub feet: Vec3,
    /// Direction the character looks: rotation about +Y in radians, 0 looks along -Z.
    pub yaw: f32,
}

/// The loaded map's spawn points, in a fixed order. Empty until a map is loaded.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct SpawnPoints(pub Vec<SpawnPoint>);

/// A place of the map where something to pick up appears.
#[derive(Debug, Clone, PartialEq)]
pub struct PickupSpot {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    /// What belongs here (`health`, `weapon`): the game says what each kind holds.
    pub kind: String,
    /// The ground under it, in metres, Y up.
    pub feet: Vec3,
}

/// The loaded map's pickup spots, in a fixed order. Empty until a map is loaded.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct PickupSpots(pub Vec<PickupSpot>);

/// A place of the map where a monster lives (crawler plan phase 3): it appears here, returns here
/// when it gives up a chase and comes back here after its respawn time.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSpot {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    /// Which monster (an id of the game's monster data).
    pub kind: String,
    pub feet: Vec3,
    pub yaw: f32,
}

/// The loaded map's monster spots, in a fixed order.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct MonsterSpots(pub Vec<MonsterSpot>);

/// A place of the map where a dungeon chest stands.
#[derive(Debug, Clone, PartialEq)]
pub struct ChestSpot {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    /// Which kind of chest (the game says what each kind holds).
    pub kind: String,
    pub feet: Vec3,
    pub yaw: f32,
}

/// The loaded map's dungeon chest spots, in a fixed order.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct ChestSpots(pub Vec<ChestSpot>);
