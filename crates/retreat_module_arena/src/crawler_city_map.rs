//! `crawler_city`: a **placeholder** graybox for the crawler (crawler plan, phases 1 and 3). Two
//! areas of one map, far apart: the safe city (80 x 80 m, walled, a plaza with a fountain, houses
//! and market stalls; new characters start on the plaza) and the placeholder dungeon 500 m east
//! (60 x 50 m: an entrance hall, a pillared middle room and a back room joined by doorways, with
//! monster spots and two chest spots; decided with the user: dungeons are hand-built later, one
//! placeholder map for now). Phase 2: the town chest and the gold deposit; phase 5: the NPC
//! vendor's stall and the market board south of the plaza. Phase 4: a city portal into the dungeon north of the plaza, the
//! dungeon's fixed entrance at the west end of its hall, spawn points in every room and three
//! extraction spots. Metres, Y up. Every shape, size, spot and rule number here is a
//! placeholder. The first city block (2026-11-29): the two northern houses, a well and street props
//! are sized for licensed art a game may draw over them (`house_1`, `tavern` and the props; see the
//! note at `CITY_BOXES`).

use bevy::math::ops;
use bevy::prelude::*;
use retreat_gameplay_api::{
    Area, AreaId, AreaRules, ChestSpot, DungeonEntrance, EntryPortalSpot, ExtractionSpot,
    MonsterSpot, ServiceSpot, SpawnPoint,
};

use crate::map::{ArenaMap, MapPiece, PieceKind};

use PieceKind::{Cover, Floor, Pillar, Wall};

/// `(name, kind, min corner, max corner)` in metres.
type MetreBox = (&'static str, PieceKind, [f32; 3], [f32; 3]);

/// Half the city's width (the city spans -40..40 on x and z).
const CITY_HALF: f32 = 40.0;
/// Where the placeholder dungeon's middle is on x, and its half sizes.
const DUNGEON_X: f32 = 500.0;
const DUNGEON_HALF_X: f32 = 30.0;
const DUNGEON_HALF_Z: f32 = 25.0;
const WALL_HEIGHT: f32 = 4.0;

#[rustfmt::skip]
const CITY_BOXES: &[MetreBox] = &[
    // Thick floor whose top is height 0.
    ("city_floor", Floor, [-40.0, -2.0, -40.0], [40.0, 0.0, 40.0]),
    ("city_wall_north", Wall, [-41.0, 0.0, -41.0], [41.0, WALL_HEIGHT, -40.0]),
    ("city_wall_south", Wall, [-41.0, 0.0, 40.0], [41.0, WALL_HEIGHT, 41.0]),
    ("city_wall_west", Wall, [-41.0, 0.0, -40.0], [-40.0, WALL_HEIGHT, 40.0]),
    ("city_wall_east", Wall, [40.0, 0.0, -40.0], [41.0, WALL_HEIGHT, 40.0]),
    // The plaza's fountain.
    ("fountain", Cover, [-2.0, 0.0, -2.0], [2.0, 0.8, 2.0]),
    // Houses around the plaza. The first city block (2026-11-29) sizes the two northern ones and the
    // street props after licensed art a game may draw in their place (Dungeon-Crawler's Medieval
    // Town pack: `house_1` a 10 x 16 m house, `tavern` the 27.5 x 23 m tavern); the boxes are their
    // collisions and stay the look wherever the art is missing.
    ("house_1", Wall, [-30.0, 0.0, -35.0], [-20.0, 8.0, -19.0]),
    ("tavern", Wall, [11.25, 0.0, -38.5], [38.75, 8.0, -15.5]),
    // Street props of the first block, in front of the tavern and the house.
    ("street_light_west", Pillar, [-10.7, 0.0, -17.7], [-9.3, 3.8, -16.3]),
    ("street_light_east", Pillar, [9.3, 0.0, -17.7], [10.7, 3.8, -16.3]),
    ("barrel_1", Cover, [12.35, 0.0, -14.15], [13.65, 1.5, -12.85]),
    ("barrel_2", Cover, [13.75, 0.0, -14.15], [15.05, 1.5, -12.85]),
    ("barrel_open", Cover, [15.35, 0.0, -14.15], [16.65, 1.5, -12.85]),
    ("grain_bag", Cover, [17.3, 0.0, -13.9], [17.9, 0.6, -13.3]),
    ("crate_1", Cover, [19.0, 0.0, -14.1], [20.0, 1.0, -13.1]),
    ("barrow", Cover, [22.27, 0.0, -13.9], [25.73, 1.0, -12.5]),
    ("bench", Cover, [-25.77, 0.0, -17.83], [-24.23, 1.1, -17.17]),
    ("well", Cover, [-16.95, 0.0, -0.8], [-15.05, 1.2, 0.8]),
    ("house_southwest", Wall, [-32.0, 0.0, 18.0], [-20.0, 5.0, 30.0]),
    ("house_southeast", Wall, [20.0, 0.0, 20.0], [30.0, 6.0, 32.0]),
    // Market stalls south of the fountain (phase 5): the NPC vendor's stall at the west end and
    // the player market's board at the east end; the spots in `SERVICES` stand in front of them.
    ("vendor_stall", Cover, [-14.0, 0.0, 14.0], [-10.0, 1.2, 16.0]),
    ("stall_2", Cover, [-6.0, 0.0, 14.0], [-2.0, 1.2, 16.0]),
    ("stall_3", Cover, [2.0, 0.0, 14.0], [6.0, 1.2, 16.0]),
    ("market_board", Cover, [10.0, 0.0, 14.0], [14.0, 1.2, 16.0]),
    // The town chest (phase 2) and the gold deposit counter, north of the fountain; the spots in
    // `SERVICES` stand in front of them.
    ("town_chest", Cover, [-9.0, 0.0, -14.0], [-6.0, 1.0, -12.5]),
    ("deposit_counter", Cover, [6.0, 0.0, -14.0], [9.0, 1.2, -12.5]),
    // The city kit's assembly (2026-11-30, Dungeon-Crawler `src/city_layout.rs` draws its art
    // over these boxes): more houses along the streets, two landmark towers, the city wall's
    // corner towers and gate, tree trunks and the bigger street props. Each box is the plaster
    // footprint of its building (eaves and beams may stand ~0.5 m past it) or the trunk of a
    // tree. All stand clear of the plaza, the services, the city portal and the walking routes
    // (checked by `the_crawler_city_keeps_its_walks_to_every_service_and_the_portal_open`).
    ("house_north", Wall, [-17.0, 0.0, -38.5], [-7.0, 8.0, -26.5]),
    ("house_west", Wall, [-37.5, 0.0, -14.0], [-25.5, 8.0, -4.0]),
    ("house_west_small", Wall, [-37.0, 0.0, -2.0], [-30.2, 5.0, 5.5]),
    ("house_east", Wall, [28.0, 0.0, 1.0], [38.0, 8.0, 17.0]),
    ("house_south_west", Wall, [-17.0, 0.0, 22.0], [-5.0, 8.0, 32.0]),
    ("house_south_east", Wall, [5.0, 0.0, 24.0], [11.8, 5.0, 31.5]),
    ("watch_tower", Wall, [-2.3, 0.0, -36.8], [2.3, 20.0, -32.2]),
    ("bell_tower", Wall, [28.8, 0.0, -9.2], [33.2, 16.0, -4.8]),
    ("city_gate", Wall, [-3.75, 0.0, 38.75], [3.75, 10.0, 42.25]),
    ("city_tower_north_west", Wall, [-43.5, 0.0, -43.5], [-37.5, 15.0, -37.5]),
    // Clipped at the tavern's back (z -38.5): the tower's body hides the tavern's yard corner.
    ("city_tower_north_east", Wall, [37.5, 0.0, -43.5], [43.5, 15.0, -38.5]),
    ("city_tower_south_west", Wall, [-43.5, 0.0, 37.5], [-37.5, 15.0, 43.5]),
    ("city_tower_south_east", Wall, [37.5, 0.0, 37.5], [43.5, 15.0, 43.5]),
    ("tree_north_west", Pillar, [-36.3, 0.0, -30.3], [-35.7, 3.0, -29.7]),
    ("tree_west_yard", Pillar, [-34.3, 0.0, -21.8], [-33.7, 3.0, -21.2]),
    ("tree_north", Pillar, [-4.8, 0.0, -37.3], [-4.2, 3.0, -36.7]),
    ("tree_north_east", Pillar, [6.2, 0.0, -36.8], [6.8, 3.0, -36.2]),
    ("tree_west_garden", Pillar, [-22.8, 0.0, 12.7], [-22.2, 3.0, 13.3]),
    ("tree_east_square", Pillar, [21.7, 0.0, 7.7], [22.3, 3.0, 8.3]),
    ("tree_south_east", Pillar, [34.7, 0.0, 25.7], [35.3, 3.0, 26.3]),
    ("tree_south_east_corner", Pillar, [32.2, 0.0, 33.2], [32.8, 3.0, 33.8]),
    ("tree_south_west", Pillar, [-35.8, 0.0, 33.7], [-35.2, 3.0, 34.3]),
    ("tree_south_west_back", Pillar, [-27.3, 0.0, 35.7], [-26.7, 3.0, 36.3]),
    ("tree_south", Pillar, [15.2, 0.0, 35.2], [15.8, 3.0, 35.8]),
    ("cart_market", Cover, [-9.3, 0.0, 18.3], [-6.7, 1.0, 19.7]),
    ("log_pile_west", Cover, [-34.5, 0.0, -18.25], [-33.5, 1.0, -15.75]),
    ("cart_east", Cover, [16.3, 0.0, 16.8], [17.7, 1.0, 19.4]),
];

#[rustfmt::skip]
const DUNGEON_BOXES: &[MetreBox] = &[
    ("dungeon_floor", Floor, [470.0, -2.0, -25.0], [530.0, 0.0, 25.0]),
    ("dungeon_wall_north", Wall, [469.0, 0.0, -26.0], [531.0, WALL_HEIGHT, -25.0]),
    ("dungeon_wall_south", Wall, [469.0, 0.0, 25.0], [531.0, WALL_HEIGHT, 26.0]),
    ("dungeon_wall_west", Wall, [469.0, 0.0, -25.0], [470.0, WALL_HEIGHT, 25.0]),
    ("dungeon_wall_east", Wall, [530.0, 0.0, -25.0], [531.0, WALL_HEIGHT, 25.0]),
    // Between the entrance hall and the middle room, a doorway at z -4..4.
    ("dungeon_wall_a_north", Wall, [490.0, 0.0, -25.0], [491.0, WALL_HEIGHT, -4.0]),
    ("dungeon_wall_a_south", Wall, [490.0, 0.0, 4.0], [491.0, WALL_HEIGHT, 25.0]),
    // Between the middle room and the back room, a doorway at z 6..12.
    ("dungeon_wall_b_north", Wall, [510.0, 0.0, -25.0], [511.0, WALL_HEIGHT, 6.0]),
    ("dungeon_wall_b_south", Wall, [510.0, 0.0, 12.0], [511.0, WALL_HEIGHT, 25.0]),
    ("dungeon_pillar_1", Pillar, [497.0, 0.0, -12.0], [499.0, WALL_HEIGHT, -10.0]),
    ("dungeon_pillar_2", Pillar, [502.0, 0.0, 10.0], [504.0, WALL_HEIGHT, 12.0]),
    ("dungeon_crates", Cover, [520.0, 0.0, -18.0], [523.0, 1.2, -15.0]),
];

/// Monster spots of the placeholder dungeon `(name, kind, x, z)`; kinds are the testbed's
/// placeholder data (`rat`, `skeleton`, `brute`).
const MONSTER_SPOTS: &[(&str, &str, f32, f32)] = &[
    ("hall_rat_north", "rat", 484.0, -15.0),
    ("hall_rat_south", "rat", 484.0, 15.0),
    ("middle_skeleton_north", "skeleton", 500.0, -18.0),
    ("middle_skeleton_south", "skeleton", 500.0, 18.0),
    ("middle_rat", "rat", 505.0, 0.0),
    ("back_brute", "brute", 522.0, 5.0),
];

/// Chest spots `(name, kind, x, z)` (kinds: the testbed's `small` and `big`).
const CHEST_SPOTS: &[(&str, &str, f32, f32)] = &[
    ("middle_chest", "small", 495.0, 20.0),
    ("back_chest", "big", 526.0, -21.0),
];

/// Services `(kind, x, z)` in the city (feet height 0), in front of their boxes (placeholders).
/// Kinds are the services' modules' spot kinds: `town_chest`, `deposit` (wallet), `vendor`
/// (npc_vendor) and `market` (phase 5).
const SERVICES: &[(&str, f32, f32)] = &[
    ("town_chest", -7.5, -11.0),
    ("deposit", 7.5, -11.0),
    ("vendor", -12.0, 12.0),
    ("market", 12.0, 12.0),
];
/// How near a character must stand to use a service (placeholder).
const SERVICE_REACH: f32 = 2.5;

/// Where characters start in the city: a ring around the fountain, looking at it.
const CITY_SPAWN_RADIUS: f32 = 8.0;
const CITY_SPAWN_COUNT: usize = 8;
/// Spawn points of the placeholder dungeon `(x, z)`, looking east: the entrance hall first (the
/// test travel lands on the first), then one in each room. Real entries arrive at the dungeon's
/// fixed entrance (`DUNGEON_ENTRANCES`).
const DUNGEON_ARRIVALS: &[(f32, f32)] = &[
    (474.0, -6.0),
    (474.0, 0.0),
    (474.0, 6.0),
    (478.0, 21.0),
    (495.0, -4.0),
    (516.0, -8.0),
];
/// The city's portal into the placeholder dungeon `(name, x, z, area)`: north of the plaza.
const ENTRY_PORTALS: &[(&str, f32, f32, &str)] =
    &[("dungeon_gate", 0.0, -25.0, "dungeon_placeholder")];
/// How near a character must stand to use a city portal (placeholder).
const PORTAL_REACH: f32 = 2.0;
/// The placeholder dungeon's fixed entrance portal `(name, x, z)`, at the west end of the entrance
/// hall, facing east: everyone entering the dungeon arrives here (decided with the user).
const DUNGEON_ENTRANCES: &[(&str, f32, f32)] = &[("hall_entrance", 472.5, 0.0)];
/// How near a character must stand to leave through the entrance (placeholder).
const ENTRANCE_REACH: f32 = 1.5;
/// Where extraction portals may open in the placeholder dungeon `(name, x, z)`: one in each room,
/// each outside the notice radius of the monsters around it (placeholders).
const EXTRACTION_SPOTS: &[(&str, f32, f32)] = &[
    ("hall_corner", 474.0, -21.0),
    ("middle_west", 494.0, 4.0),
    ("back_east", 526.0, 18.0),
];

pub fn crawler_city_map() -> ArenaMap {
    let pieces = CITY_BOXES
        .iter()
        .chain(DUNGEON_BOXES)
        .map(|&(name, kind, min, max)| MapPiece {
            name: name.to_string(),
            kind,
            min: min.into(),
            max: max.into(),
        })
        .collect();
    let mut spawn_points: Vec<SpawnPoint> = (0..CITY_SPAWN_COUNT)
        .map(|index| {
            let angle = std::f32::consts::TAU * index as f32 / CITY_SPAWN_COUNT as f32;
            let (x, z) = (
                CITY_SPAWN_RADIUS * ops::sin(angle),
                CITY_SPAWN_RADIUS * ops::cos(angle),
            );
            SpawnPoint {
                feet: Vec3::new(x, 0.0, z),
                // Yaw 0 looks along -Z, so this looks from (x, z) at the fountain.
                yaw: ops::atan2(x, z),
            }
        })
        .collect();
    spawn_points.extend(DUNGEON_ARRIVALS.iter().map(|&(x, z)| SpawnPoint {
        feet: Vec3::new(x, 0.0, z),
        // Looking along +X (east, into the room).
        yaw: -std::f32::consts::FRAC_PI_2,
    }));
    ArenaMap {
        half_extent: DUNGEON_X + DUNGEON_HALF_X + 2.0,
        pieces,
        spawn_points,
        pickup_spots: Vec::new(),
        service_spots: SERVICES
            .iter()
            .map(|&(kind, x, z)| ServiceSpot {
                kind: kind.to_string(),
                position: Vec3::new(x, 0.0, z),
                radius: SERVICE_REACH,
            })
            .collect(),
        monster_spots: MONSTER_SPOTS
            .iter()
            .map(|&(name, kind, x, z)| MonsterSpot {
                name: name.to_string(),
                kind: kind.to_string(),
                feet: Vec3::new(x, 0.0, z),
                // Facing the entrance (west).
                yaw: std::f32::consts::FRAC_PI_2,
            })
            .collect(),
        chest_spots: CHEST_SPOTS
            .iter()
            .map(|&(name, kind, x, z)| ChestSpot {
                name: name.to_string(),
                kind: kind.to_string(),
                feet: Vec3::new(x, 0.0, z),
                yaw: 0.0,
            })
            .collect(),
        entry_portals: ENTRY_PORTALS
            .iter()
            .map(|&(name, x, z, area)| EntryPortalSpot {
                name: name.to_string(),
                position: Vec3::new(x, 0.0, z),
                radius: PORTAL_REACH,
                dungeon: AreaId(area.to_string()),
            })
            .collect(),
        dungeon_entrances: DUNGEON_ENTRANCES
            .iter()
            .map(|&(name, x, z)| DungeonEntrance {
                name: name.to_string(),
                feet: Vec3::new(x, 0.0, z),
                // Looking along +X (east, into the hall).
                yaw: -std::f32::consts::FRAC_PI_2,
                radius: ENTRANCE_REACH,
            })
            .collect(),
        extraction_spots: EXTRACTION_SPOTS
            .iter()
            .map(|&(name, x, z)| ExtractionSpot {
                name: name.to_string(),
                feet: Vec3::new(x, 0.0, z),
            })
            .collect(),
        areas: vec![
            Area {
                id: AreaId("city".to_string()),
                name: "City".to_string(),
                rules: AreaRules {
                    safe: true,
                    pvp: false,
                    tier: 0,
                    max_entry_level: None,
                },
                min: Vec2::splat(-CITY_HALF),
                max: Vec2::splat(CITY_HALF),
                home: true,
            },
            Area {
                id: AreaId("dungeon_placeholder".to_string()),
                name: "Placeholder dungeon".to_string(),
                // Placeholder rules until the dungeon phase decides them.
                rules: AreaRules {
                    safe: false,
                    pvp: true,
                    tier: 1,
                    max_entry_level: Some(9),
                },
                min: Vec2::new(DUNGEON_X - DUNGEON_HALF_X, -DUNGEON_HALF_Z),
                max: Vec2::new(DUNGEON_X + DUNGEON_HALF_X, DUNGEON_HALF_Z),
                home: false,
            },
        ],
    }
}
