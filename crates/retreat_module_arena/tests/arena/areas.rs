//! The rules of maps with areas (a safe home city and a dungeon), on a small test map: the module's
//! own rules, independent of any game's map.

use bevy::prelude::*;
use retreat_gameplay_api::{
    Area, AreaId, AreaRules, ChestSpot, DungeonEntrance, EntryPortalSpot, ExtractionSpot,
    MAX_PLAYERS, MapAreas, MonsterSpot, SpawnPoint,
};
use retreat_module_arena::*;

fn floor(name: &str, min: [f32; 3], max: [f32; 3], kind: PieceKind) -> MapPiece {
    MapPiece {
        name: name.to_string(),
        kind,
        min: min.into(),
        max: max.into(),
    }
}

fn area(id: &str, safe: bool, min: Vec2, max: Vec2, home: bool) -> Area {
    Area {
        id: AreaId(id.to_string()),
        name: id.to_string(),
        rules: AreaRules {
            safe,
            pvp: !safe,
            tier: u32::from(!safe),
            max_entry_level: None,
        },
        min,
        max,
        home,
    }
}

/// A 40 x 40 m safe home city around the origin and a 40 x 40 m dungeon 100 m east, each with a
/// solid box; a portal from the city into the dungeon, its one entrance, a monster, a chest and an
/// extraction spot.
pub fn two_area_map() -> ArenaMap {
    let mut spawn_points: Vec<SpawnPoint> = (0..MAX_PLAYERS)
        .map(|index| SpawnPoint {
            feet: Vec3::new(-14.0 + 4.0 * index as f32, 0.0, -10.0),
            yaw: 0.0,
        })
        .collect();
    spawn_points.push(SpawnPoint {
        feet: Vec3::new(85.0, 0.0, -10.0),
        yaw: 0.0,
    });
    ArenaMap {
        half_extent: 121.0,
        pieces: vec![
            floor(
                "city_floor",
                [-20.0, -2.0, -20.0],
                [20.0, 0.0, 20.0],
                PieceKind::Floor,
            ),
            floor(
                "city_block",
                [5.0, 0.0, 5.0],
                [8.0, 3.0, 8.0],
                PieceKind::Wall,
            ),
            floor(
                "dungeon_floor",
                [80.0, -2.0, -20.0],
                [120.0, 0.0, 20.0],
                PieceKind::Floor,
            ),
            floor(
                "dungeon_pillar",
                [100.0, 0.0, -2.0],
                [102.0, 3.0, 2.0],
                PieceKind::Pillar,
            ),
        ],
        spawn_points,
        pickup_spots: Vec::new(),
        service_spots: Vec::new(),
        areas: vec![
            area("city", true, Vec2::splat(-20.0), Vec2::splat(20.0), true),
            area(
                "dungeon",
                false,
                Vec2::new(80.0, -20.0),
                Vec2::new(120.0, 20.0),
                false,
            ),
        ],
        monster_spots: vec![MonsterSpot {
            name: "rat".to_string(),
            kind: "rat".to_string(),
            feet: Vec3::new(110.0, 0.0, 0.0),
            yaw: 0.0,
        }],
        chest_spots: vec![ChestSpot {
            name: "chest".to_string(),
            kind: "small".to_string(),
            feet: Vec3::new(115.0, 0.0, 10.0),
            yaw: 0.0,
        }],
        entry_portals: vec![EntryPortalSpot {
            name: "portal".to_string(),
            position: Vec3::new(0.0, 0.0, 15.0),
            radius: 2.0,
            dungeon: AreaId("dungeon".to_string()),
        }],
        extraction_spots: vec![ExtractionSpot {
            name: "exit".to_string(),
            feet: Vec3::new(115.0, 0.0, -10.0),
        }],
        dungeon_entrances: vec![DungeonEntrance {
            name: "entrance".to_string(),
            feet: Vec3::new(82.0, 0.0, 0.0),
            yaw: 0.0,
            radius: 1.5,
        }],
    }
}

fn problems(map: &ArenaMap) -> String {
    validate_map(map).join("\n")
}

#[test]
fn the_two_area_test_map_is_valid() {
    let map = two_area_map();
    assert_eq!(validate_map(&map), Vec::<String>::new());
    let areas = MapAreas(map.areas.clone());
    assert_eq!(areas.home().unwrap().id.0, "city");
}

#[test]
fn a_map_with_areas_needs_every_spawn_point_inside_one_and_a_single_home() {
    let mut map = two_area_map();
    map.spawn_points.push(SpawnPoint {
        feet: Vec3::new(50.0, 0.0, 0.0),
        yaw: 0.0,
    });
    map.pieces.push(floor(
        "gap_floor",
        [40.0, -2.0, -5.0],
        [60.0, 0.0, 5.0],
        PieceKind::Floor,
    ));
    assert!(
        problems(&map).contains("is in no area"),
        "{}",
        problems(&map)
    );
    let mut map = two_area_map();
    map.areas[1].home = true;
    assert!(
        problems(&map).contains("2 home areas"),
        "{}",
        problems(&map)
    );
    let mut map = two_area_map();
    map.areas[0].rules.pvp = true;
    assert!(
        problems(&map).contains("cannot allow PvP"),
        "{}",
        problems(&map)
    );
    let mut map = two_area_map();
    map.areas[1].min = Vec2::new(10.0, -10.0);
    assert!(problems(&map).contains("overlap"), "{}", problems(&map));
}

#[test]
fn spots_inside_geometry_and_portals_to_missing_areas_are_named() {
    let mut map = two_area_map();
    map.monster_spots[0].feet = Vec3::new(101.0, 0.0, 0.0);
    map.extraction_spots[0].feet = Vec3::new(101.0, 0.0, 1.0);
    map.entry_portals[0].dungeon = AreaId("nowhere".to_string());
    let text = problems(&map);
    assert!(text.contains("monster spot `rat`"), "{text}");
    assert!(text.contains("extraction spot `exit`"), "{text}");
    assert!(text.contains("leads to area `nowhere`"), "{text}");
}

#[test]
fn a_portal_into_a_dungeon_without_exactly_one_entrance_is_refused() {
    let mut map = two_area_map();
    map.dungeon_entrances.clear();
    let text = problems(&map);
    assert!(text.contains("has 0 entrances"), "{text}");
}
