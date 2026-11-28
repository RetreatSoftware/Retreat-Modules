//! The expedition (crawler plan, phase 4): entering a dungeon, arrival protection, extraction,
//! death and its return, the disconnect linger, map markers and announcements.
//!
//! | Type | Written by | Read by |
//! |---|---|---|
//! | [`EntryPortalSpots`], [`DungeonEntrances`], [`ExtractionSpots`] (resources, map data) | the map module | entry portals, extraction portals, minimap |
//! | [`Protection`] (component, shared) | entry portals (on arrival; counted down, cancelled by attacking) | `crawler_health` (no hit lands), HUD |
//! | [`AttackStarted`] (message, written by command handlers before `GameplaySystems::Act`) | melee, ranged, abilities | entry portals (cancel the protection) |
//! | [`Lingering`] (component, shared) | `player_spawn` (a disconnected body left in a dangerous area) | HUD, visuals |
//! | [`MapMarker`] (component, shared, with the engine's `NetPose`) | entry portals, extraction portals, PvP rules | minimap |
//! | [`Announcement`] (component, shared, with `NetPose`) | entry portals | HUD |
//! | [`ReviveRequested`] (message, `GameplaySystems::Rewards`) | death return | `crawler_health` (in `Respawned`) |
//! | [`GameWorld`] (resource) | `account` (its world id) | modules that save per world (corpses) |
//!
//! Helpers every module that moves a character between areas uses: [`city_arrival`] (where a
//! character lands in the home area) and [`send_character_to`] (teleport, area and facing at once).
//!
//! **Arrival** (decided with the user 2026-11-28, changing the bible's random arrival point): each
//! dungeon has one fixed, permanent entrance portal ([`DungeonEntrances`], map data) where every
//! character entering it arrives.

use bevy::prelude::*;
use retreat_engine_api::{NetState, PhysicsTeleport, RetiredEntity};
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

/// The fixed, permanent entrance portal of a dungeon (map data; see the module docs): where every
/// character entering the dungeon arrives (its feet and facing) and how near a character's feet must
/// be to use it.
#[derive(Debug, Clone, PartialEq)]
pub struct DungeonEntrance {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    pub feet: Vec3,
    pub yaw: f32,
    pub radius: f32,
}

/// The loaded map's dungeon entrances (at most one per area).
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct DungeonEntrances(pub Vec<DungeonEntrance>);

impl DungeonEntrances {
    /// The entrance lying in area `area`.
    pub fn of_area(&self, areas: &MapAreas, area: &AreaId) -> Option<&DungeonEntrance> {
        self.0.iter().find(|entrance| {
            areas
                .at(entrance.feet)
                .is_some_and(|found| found.id == *area)
        })
    }

    /// The entrance whose reach holds `feet`.
    pub fn near(&self, feet: Vec3) -> Option<&DungeonEntrance> {
        self.0
            .iter()
            .find(|entrance| entrance.feet.xz().distance(feet.xz()) <= entrance.radius)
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
    /// A dungeon's fixed entrance portal.
    EntrancePortal,
    /// An open extraction portal.
    ExtractionPortal,
    /// Where a player who killed a player is (a brief, faint mark).
    KillReveal,
    /// A member of this machine's character's party (crawler phase 5; each mark is private to the
    /// member who sees it).
    PartyMember,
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
/// its area). `ticks_left` counts down from `lifetime_ticks` on the machine that decides the game;
/// the owner removes it. The newest announcement is the one with the least time gone
/// ([`Announcement::age_ticks`]), whatever its lifetime.
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Announcement {
    pub text: String,
    pub ticks_left: u32,
    /// How long it is shown in all.
    pub lifetime_ticks: u32,
}

impl Announcement {
    /// A new announcement shown for `lifetime_ticks`.
    pub fn new(text: impl Into<String>, lifetime_ticks: u32) -> Self {
        Self {
            text: text.into(),
            ticks_left: lifetime_ticks,
            lifetime_ticks,
        }
    }

    /// Ticks since it was made (0: new).
    pub fn age_ticks(&self) -> u32 {
        self.lifetime_ticks.saturating_sub(self.ticks_left)
    }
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

    #[test]
    fn an_announcement_knows_its_age_whatever_its_lifetime() {
        let mut long = Announcement::new("long", 5000);
        long.ticks_left = 4000;
        let short = Announcement::new("short", 100);
        assert_eq!(long.age_ticks(), 1000);
        assert_eq!(short.age_ticks(), 0, "the newer one, though it ends sooner");
    }

    #[test]
    fn each_dungeon_has_its_entrance() {
        let area = |id: &str, x: f32| crate::Area {
            id: AreaId(id.to_string()),
            name: id.to_string(),
            rules: crate::AreaRules {
                safe: false,
                pvp: true,
                tier: 1,
                max_entry_level: None,
            },
            min: Vec2::new(x - 10.0, -10.0),
            max: Vec2::new(x + 10.0, 10.0),
            home: false,
        };
        let areas = MapAreas(vec![area("a", 0.0), area("b", 100.0)]);
        let entrances = DungeonEntrances(vec![DungeonEntrance {
            name: "b_gate".to_string(),
            feet: Vec3::new(95.0, 0.0, 0.0),
            yaw: 0.0,
            radius: 1.5,
        }]);
        let b = entrances.of_area(&areas, &AreaId("b".to_string())).unwrap();
        assert_eq!(b.name, "b_gate");
        assert!(
            entrances
                .of_area(&areas, &AreaId("a".to_string()))
                .is_none()
        );
        assert!(entrances.near(Vec3::new(96.0, 0.0, 0.5)).is_some());
        assert!(entrances.near(Vec3::new(98.0, 0.0, 0.0)).is_none());
    }
}
