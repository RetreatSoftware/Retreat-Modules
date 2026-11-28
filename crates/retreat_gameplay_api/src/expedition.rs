//! The expedition (crawler plan, phase 4): entering a dungeon, arrival protection, extraction,
//! death and its return, the disconnect linger, map markers and announcements.
//!
//! | Type | Written by | Read by |
//! |---|---|---|
//! | [`EntryPortalSpots`], [`ExtractionSpots`] (resources, map data) | the map module | entry portals, extraction portals, minimap |
//! | [`Protection`] (component, shared) | entry portals (on arrival; counted down, cancelled by attacking) | `crawler_health` (no hit lands), HUD |
//! | [`AttackStarted`] (message, written by command handlers before `GameplaySystems::Act`) | melee, ranged, abilities | entry portals (cancel the protection) |
//! | [`Lingering`] (component, shared) | `player_spawn` (a disconnected body left in a dangerous area) | HUD, visuals |
//! | [`MapMarker`] (component, shared, with the engine's `NetPose`) | entry portals, extraction portals, PvP rules | minimap |
//! | [`Announcement`] (component, shared, with `NetPose`) | entry portals | HUD |
//! | [`ReviveRequested`] (message, `GameplaySystems::Rewards`) | death return | `crawler_health` (in `Respawned`) |
//! | [`GameWorld`] (resource) | `account` (its world id) | modules that save per world (corpses) |
//!
//! Helpers every module that moves a character between areas uses: [`city_arrival`] (where a
//! character lands in the home area), [`random_arrival`] (a random spawn point of an area: the
//! bible's random arrival point) and [`send_character_to`] (teleport, area and facing at once).

use bevy::prelude::*;
use retreat_engine_api::{NetState, PhysicsTeleport, RetiredEntity, SimulationRng};
use serde::{Deserialize, Serialize};

use crate::{
    AreaId, CharacterSize, InArea, LookAngles, MapAreas, PlayerId, SpawnPoint, SpawnPoints,
    choose_spawn_point,
};

/// A static portal of the city that takes a character into a dungeon (map data).
#[derive(Debug, Clone, PartialEq)]
pub struct EntryPortalSpot {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    /// Where it stands (feet height) and how near a character's feet must be to use it.
    pub position: Vec3,
    pub radius: f32,
    /// The dungeon area it leads to.
    pub dungeon: AreaId,
}

/// The loaded map's entry portals.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct EntryPortalSpots(pub Vec<EntryPortalSpot>);

impl EntryPortalSpots {
    /// The portal whose reach holds `feet` (the nearest when several do).
    pub fn near(&self, feet: Vec3) -> Option<&EntryPortalSpot> {
        self.0
            .iter()
            .filter(|spot| spot.position.xz().distance(feet.xz()) <= spot.radius)
            .min_by(|a, b| {
                let da = a.position.xz().distance(feet.xz());
                let db = b.position.xz().distance(feet.xz());
                da.total_cmp(&db).then_with(|| a.name.cmp(&b.name))
            })
    }
}

/// A place of a dungeon where an extraction portal may open (map data; its area is the one its
/// feet are in).
#[derive(Debug, Clone, PartialEq)]
pub struct ExtractionSpot {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    pub feet: Vec3,
}

/// The loaded map's extraction spots.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct ExtractionSpots(pub Vec<ExtractionSpot>);

/// Arrival protection (shared, on a body): nothing hurts it for `ticks_left` more ticks. Ended at
/// once when the protected character attacks (bible: 4 s, cancelled by attacking).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Protection {
    pub ticks_left: u32,
}

impl NetState for Protection {
    const ID: &'static str = "gameplay.protection";
}

/// "This body started an attack or an ability." Written by the attack command handlers (they run
/// before the gameplay sets), read in `GameplaySystems::Act` or later in the same tick.
#[derive(Message, Debug, Clone, Copy, PartialEq, Eq)]
pub struct AttackStarted {
    pub attacker: Entity,
}

/// A body whose player disconnected outside a safe area (shared): it stays in the world,
/// vulnerable, for `ticks_left` more ticks (decided with the user: the body stays a while).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Lingering {
    pub ticks_left: u32,
}

impl NetState for Lingering {
    const ID: &'static str = "gameplay.lingering";
}

/// What a map marker shows.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum MarkerKind {
    /// Where a character arrived (an announced entrance portal).
    EntrancePortal,
    /// An open extraction portal.
    ExtractionPortal,
    /// Where a player who killed a player is (a brief, faint mark).
    KillReveal,
}

/// A mark on the minimap (shared) at the entity's `NetPose`. The module that makes it owns its life.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct MapMarker {
    pub kind: MarkerKind,
}

impl NetState for MapMarker {
    const ID: &'static str = "gameplay.map_marker";
}

/// A message for everyone who receives the entity (shared; the engine sends it to the clients of
/// its area). `ticks_left` counts down on the machine that decides the game; the owner removes it.
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Announcement {
    pub text: String,
    pub ticks_left: u32,
}

impl NetState for Announcement {
    const ID: &'static str = "gameplay.announcement";
}

/// "Bring `target` back to life with full health." Written by death return in
/// `GameplaySystems::Rewards`; the health module acts on it in `GameplaySystems::Respawned`.
#[derive(Message, Debug, Clone, Copy, PartialEq, Eq)]
pub struct ReviveRequested {
    pub target: Entity,
}

/// The world (server) this app is, for records kept per world (`account` sets it from its config
/// and `account.world`). Lowercase letters, digits, `_`, `-`.
#[derive(Resource, Debug, Clone, PartialEq, Eq)]
pub struct GameWorld(pub String);

impl Default for GameWorld {
    fn default() -> Self {
        Self("default".to_string())
    }
}

/// Feet of every live character except `except`.
fn other_feet(world: &mut World, except: Option<Entity>) -> Vec<Vec3> {
    let size = *world.resource::<CharacterSize>();
    world
        .query_filtered::<(Entity, &Transform), (With<PlayerId>, Without<RetiredEntity>)>()
        .iter(world)
        .filter(|(entity, _)| Some(*entity) != except)
        .map(|(_, transform)| size.feet(transform.translation))
        .collect()
}

/// Where a character returning to the home area lands: the home area's spawn point farthest from
/// the other characters (`except` is the returning one). `None` without a home area or points.
pub fn city_arrival(world: &mut World, except: Option<Entity>) -> Option<SpawnPoint> {
    let home = world.resource::<MapAreas>().home()?.clone();
    let points = MapAreas::spawn_points_in(&world.resource::<SpawnPoints>().0, &home);
    let occupied = other_feet(world, except);
    choose_spawn_point(&points, &occupied).map(|index| points[index])
}

/// A random spawn point of area `area` (from the simulation's seeded dice). `None` when the area has
/// none.
pub fn random_arrival(world: &mut World, area: &AreaId) -> Option<SpawnPoint> {
    let area = world.resource::<MapAreas>().get(&area.0)?.clone();
    let points = MapAreas::spawn_points_in(&world.resource::<SpawnPoints>().0, &area);
    if points.is_empty() {
        return None;
    }
    let roll = world.resource_mut::<SimulationRng>().0.next_u64();
    Some(points[(roll % points.len() as u64) as usize])
}

/// Puts `body` at `place`: a teleport (applied in the physics step), the area of the place at once
/// and the place's facing.
pub fn send_character_to(world: &mut World, body: Entity, place: SpawnPoint) {
    let size = *world.resource::<CharacterSize>();
    let area = world
        .resource::<MapAreas>()
        .at(place.feet)
        .map(|area| area.id.clone());
    let mut entity = world.entity_mut(body);
    entity.insert(PhysicsTeleport(size.center(place.feet)));
    if let Some(area) = area {
        entity.insert(InArea(area));
    }
    if let Some(mut look) = entity.get_mut::<LookAngles>() {
        look.yaw = place.yaw;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_nearest_portal_in_reach_is_used() {
        let spot = |name: &str, x: f32| EntryPortalSpot {
            name: name.to_string(),
            position: Vec3::new(x, 0.0, 0.0),
            radius: 2.0,
            dungeon: AreaId("d".to_string()),
        };
        let spots = EntryPortalSpots(vec![spot("a", 0.0), spot("b", 3.0)]);
        assert_eq!(spots.near(Vec3::new(1.0, 0.0, 0.0)).unwrap().name, "a");
        assert_eq!(spots.near(Vec3::new(2.0, 0.0, 0.0)).unwrap().name, "b");
        assert!(spots.near(Vec3::new(9.0, 0.0, 0.0)).is_none());
    }
}
