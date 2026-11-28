//! What a map is, and the pure rules a map must satisfy.

use bevy::prelude::*;
use retreat_gameplay_api::{
    Area, CharacterSize, ChestSpot, DungeonEntrance, EntryPortalSpot, ExtractionSpot, MAX_PLAYERS,
    MapAreas, MonsterSpot, PickupSpot, ServiceSpot, SpawnPoint,
};

/// Surfaces closer than this are touching, not overlapping (metres).
const TOUCH_TOLERANCE: f32 = 1.0e-3;

/// What a piece is for; decides its graybox color.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PieceKind {
    Floor,
    Wall,
    Platform,
    Stair,
    Cover,
    Pillar,
}

/// One axis-aligned box of a map, in metres, Y up.
#[derive(Debug, Clone, PartialEq)]
pub struct MapPiece {
    /// Unique in the map; lowercase, digits and `_`.
    pub name: String,
    pub kind: PieceKind,
    pub min: Vec3,
    pub max: Vec3,
}

impl MapPiece {
    pub fn center(&self) -> Vec3 {
        (self.min + self.max) / 2.0
    }

    pub fn size(&self) -> Vec3 {
        self.max - self.min
    }
}

/// A whole map.
#[derive(Debug, Clone, PartialEq)]
pub struct ArenaMap {
    /// The playable floor spans `-half_extent..=half_extent` on x and z.
    pub half_extent: f32,
    pub pieces: Vec<MapPiece>,
    /// At least [`MAX_PLAYERS`], so everyone can start somewhere different.
    pub spawn_points: Vec<SpawnPoint>,
    /// Where things to pick up may appear.
    pub pickup_spots: Vec<PickupSpot>,
    /// Where services are used (town chest, gold deposit), each with a reach.
    pub service_spots: Vec<ServiceSpot>,
    /// The map's areas (city, dungeons) with their rules; empty for a map without areas. When there
    /// are areas, every spawn point lies in one.
    pub areas: Vec<Area>,
    /// Where monsters live (crawler phase 3), each naming a kind of the game's monster data.
    pub monster_spots: Vec<MonsterSpot>,
    /// Where dungeon chests stand, each naming a kind of the game's chest data.
    pub chest_spots: Vec<ChestSpot>,
    /// Static portals of a safe area into a dungeon area (crawler phase 4).
    pub entry_portals: Vec<EntryPortalSpot>,
    /// Where extraction portals may open in the dungeons (crawler phase 4).
    pub extraction_spots: Vec<ExtractionSpot>,
    /// Each dungeon's one fixed entrance portal, where everyone entering it arrives (crawler phase
    /// 4, decided with the user).
    pub dungeon_entrances: Vec<DungeonEntrance>,
}

/// Why a character cannot appear at `spawn`, or `None` when it can: its bounding box (a little
/// larger than its capsule) must be inside the arena, overlap no piece and rest on one.
pub fn spawn_point_problem(map: &ArenaMap, spawn: &SpawnPoint) -> Option<String> {
    if !(spawn.feet.is_finite() && spawn.yaw.is_finite()) {
        return Some("position and yaw must be finite numbers".to_string());
    }
    let feet = spawn.feet;
    // Maps are made for the default (human) size; a smaller character fits wherever it does.
    let size = CharacterSize::default();
    let min = feet - Vec3::new(size.radius, 0.0, size.radius);
    let max = feet + Vec3::new(size.radius, size.height, size.radius);
    let limit = map.half_extent + TOUCH_TOLERANCE;
    if min.x < -limit || min.z < -limit || max.x > limit || max.z > limit {
        return Some("is outside the arena".to_string());
    }
    if let Some(piece) = map.pieces.iter().find(|piece| {
        let overlap = max.min(piece.max) - min.max(piece.min);
        overlap.min_element() > TOUCH_TOLERANCE
    }) {
        return Some(format!("is inside `{}`", piece.name));
    }
    let supported = map.pieces.iter().any(|piece| {
        (piece.max.y - feet.y).abs() <= TOUCH_TOLERANCE
            && (piece.min.x..=piece.max.x).contains(&feet.x)
            && (piece.min.z..=piece.max.z).contains(&feet.z)
    });
    (!supported).then(|| "does not stand on any piece".to_string())
}

/// Every problem of a map, each saying what to fix. Empty means the map can be loaded.
pub fn validate_map(map: &ArenaMap) -> Vec<String> {
    let mut problems = Vec::new();
    for (index, piece) in map.pieces.iter().enumerate() {
        let name = &piece.name;
        if map.pieces[..index].iter().any(|other| other.name == *name) {
            problems.push(format!("piece name `{name}` is used twice"));
        }
        if !(piece.min.is_finite() && piece.max.is_finite() && piece.size().min_element() > 0.0) {
            problems.push(format!(
                "piece `{name}` needs finite corners with min below max on every axis"
            ));
        }
    }
    if map.spawn_points.len() < MAX_PLAYERS {
        problems.push(format!(
            "{} spawn points, at least {MAX_PLAYERS} are needed",
            map.spawn_points.len()
        ));
    }
    for (index, spawn) in map.spawn_points.iter().enumerate() {
        if let Some(problem) = spawn_point_problem(map, spawn) {
            problems.push(format!("spawn point {index} at {} {problem}", spawn.feet));
        }
        let too_close = map.spawn_points[..index]
            .iter()
            .any(|other| other.feet.distance(spawn.feet) < 2.0 * CharacterSize::default().radius);
        if too_close {
            problems.push(format!("spawn point {index} overlaps an earlier one"));
        }
    }
    let areas = MapAreas(map.areas.clone());
    problems.extend(areas.problems());
    if !areas.0.is_empty() {
        for (index, spawn) in map.spawn_points.iter().enumerate() {
            if areas.at(spawn.feet).is_none() {
                problems.push(format!(
                    "spawn point {index} at {} is in no area",
                    spawn.feet
                ));
            }
        }
        if let Some(home) = areas.home()
            && MapAreas::spawn_points_in(&map.spawn_points, home).is_empty()
        {
            problems.push(format!(
                "the home area `{}` has no spawn point for new characters",
                home.id.0
            ));
        }
    }
    let mut spot_names: Vec<&str> = Vec::new();
    let monster_places = map
        .monster_spots
        .iter()
        .map(|spot| ("monster spot", &spot.name, spot.feet));
    let chest_places = map
        .chest_spots
        .iter()
        .map(|spot| ("chest spot", &spot.name, spot.feet));
    let extraction_places = map
        .extraction_spots
        .iter()
        .map(|spot| ("extraction spot", &spot.name, spot.feet));
    let portal_places = map
        .entry_portals
        .iter()
        .map(|spot| ("entry portal", &spot.name, spot.position));
    let entrance_places = map
        .dungeon_entrances
        .iter()
        .map(|spot| ("dungeon entrance", &spot.name, spot.feet));
    for portal in &map.entry_portals {
        let from = areas.at(portal.position);
        if from.is_some_and(|area| !area.rules.safe) {
            problems.push(format!(
                "entry portal `{}` must stand in a safe area (the city)",
                portal.name
            ));
        }
        match areas.get(&portal.dungeon.0) {
            None => problems.push(format!(
                "entry portal `{}` leads to area `{}`, which the map does not have",
                portal.name, portal.dungeon.0
            )),
            Some(target) => {
                let entrances = map
                    .dungeon_entrances
                    .iter()
                    .filter(|entrance| target.contains(entrance.feet))
                    .count();
                if entrances != 1 {
                    problems.push(format!(
                        "entry portal `{}` leads to `{}`, which has {entrances} entrances; a dungeon needs exactly 1 (`dungeon_entrances`)",
                        portal.name, portal.dungeon.0
                    ));
                }
            }
        }
    }
    for (what, name, feet) in monster_places
        .chain(chest_places)
        .chain(extraction_places)
        .chain(portal_places)
        .chain(entrance_places)
    {
        if spot_names.contains(&name.as_str()) {
            problems.push(format!("{what} name `{name}` is used twice"));
        }
        spot_names.push(name);
        let standing = SpawnPoint { feet, yaw: 0.0 };
        if let Some(problem) = spawn_point_problem(map, &standing) {
            problems.push(format!("{what} `{name}` at {feet} {problem}"));
        }
        if !areas.0.is_empty() && areas.at(feet).is_none() {
            problems.push(format!("{what} `{name}` at {feet} is in no area"));
        }
    }
    for (index, spot) in map.pickup_spots.iter().enumerate() {
        let name = &spot.name;
        if map.pickup_spots[..index]
            .iter()
            .any(|other| other.name == *name)
        {
            problems.push(format!("pickup spot name `{name}` is used twice"));
        }
        if name.is_empty() || name.contains(char::is_whitespace) || spot.kind.is_empty() {
            problems.push(format!(
                "pickup spot `{name}` needs a one word name and a kind"
            ));
        }
        // A player must be able to stand where it picks it up.
        let standing = SpawnPoint {
            feet: spot.feet,
            yaw: 0.0,
        };
        if let Some(problem) = spawn_point_problem(map, &standing) {
            problems.push(format!("pickup spot `{name}` at {} {problem}", spot.feet));
        }
    }
    problems
}
