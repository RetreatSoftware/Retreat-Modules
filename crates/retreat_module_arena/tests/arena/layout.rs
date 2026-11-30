//! The converted layout and the spawn point rules.

use bevy::prelude::*;
use retreat_gameplay_api::{MAX_PLAYERS, SpawnPoint};
use retreat_module_arena::*;

fn piece<'a>(map: &'a ArenaMap, name: &str) -> &'a MapPiece {
    map.pieces
        .iter()
        .find(|p| p.name == name)
        .unwrap_or_else(|| panic!("no piece `{name}`"))
}

fn at(x: f32, y: f32, z: f32) -> SpawnPoint {
    SpawnPoint {
        feet: Vec3::new(x, y, z),
        yaw: 0.0,
    }
}

#[test]
fn source_axes_map_to_retreat_axes_and_back() {
    // Source forward +X, right +Y, up +Z, in cm.
    assert_eq!(source_cm_to_retreat(Vec3::X * 100.0), Vec3::NEG_Z);
    assert_eq!(source_cm_to_retreat(Vec3::Y * 100.0), Vec3::X);
    assert_eq!(source_cm_to_retreat(Vec3::Z * 100.0), Vec3::Y);
    for source in [
        Vec3::new(800.0, -500.0, 100.0),
        Vec3::new(-3100.0, 3000.0, -200.0),
    ] {
        let back = retreat_to_source_cm(source_cm_to_retreat(source));
        assert!(back.abs_diff_eq(source, 1.0e-2), "{source} -> {back}");
    }
}

#[test]
fn the_graybox_is_valid_and_keeps_the_planned_dimensions() {
    let map = graybox_map();
    assert_eq!(validate_map(&map), Vec::<String>::new());
    assert_eq!(map.half_extent, 30.0);
    assert_eq!(piece(&map, "floor").size(), Vec3::new(60.0, 2.0, 60.0));
    assert_eq!(piece(&map, "floor").max.y, 0.0);
    assert_eq!(piece(&map, "platform_low").max.y, 1.0);
    assert_eq!(piece(&map, "platform_high").max.y, 2.0);
    // Source x 800..1600, y -500..500 (forward and right) becomes z -16..-8, x -5..5.
    assert_eq!(piece(&map, "platform_low").min, Vec3::new(-5.0, 0.0, -16.0));
    assert_eq!(piece(&map, "platform_low").max, Vec3::new(5.0, 1.0, -8.0));
}

#[test]
fn opposite_walls_mirror_each_other() {
    let map = graybox_map();
    for (a, b, axis) in [
        ("wall_west", "wall_east", Vec3::new(-1.0, 1.0, 1.0)),
        ("wall_north", "wall_south", Vec3::new(1.0, 1.0, -1.0)),
    ] {
        let (a, b) = (piece(&map, a), piece(&map, b));
        assert_eq!(a.center() * axis, b.center());
        assert_eq!(a.size(), b.size());
        assert_eq!(a.max.y, 4.0);
    }
    assert!(piece(&map, "wall_west").center().x < 0.0);
    assert!(piece(&map, "wall_north").center().z < 0.0);
}

#[test]
fn the_stairs_climb_in_ten_centimetre_steps_to_the_low_platform() {
    let map = graybox_map();
    for step in 1..=10 {
        let stair = piece(&map, &format!("stair_{step}"));
        assert!((stair.max.y - step as f32 * 0.1).abs() < 1.0e-6);
        assert!((stair.min.z + 8.0).abs() < 1.0e-6, "ends at the platform");
    }
    assert_eq!(
        piece(&map, "stair_10").max.y,
        piece(&map, "platform_low").max.y
    );
}

#[test]
fn there_is_a_clear_spawn_point_for_every_player_facing_the_center() {
    let map = graybox_map();
    assert!(map.spawn_points.len() >= MAX_PLAYERS);
    for spawn in &map.spawn_points {
        assert_eq!(spawn_point_problem(&map, spawn), None, "{spawn:?}");
        let forward = Quat::from_rotation_y(spawn.yaw) * Vec3::NEG_Z;
        let to_center = -spawn.feet.normalize();
        assert!(forward.abs_diff_eq(to_center, 1.0e-4), "{spawn:?}");
    }
}

#[test]
fn nobody_can_spawn_inside_geometry_outside_or_in_the_air() {
    let map = graybox_map();
    let problem = |spawn| spawn_point_problem(&map, &spawn).expect("must be refused");
    // Inside every solid piece above the floor.
    for solid in map.pieces.iter().filter(|p| p.kind != PieceKind::Floor) {
        let center = solid.center();
        let spawn = at(center.x, 0.0, center.z);
        assert!(
            spawn_point_problem(&map, &spawn).is_some(),
            "{}",
            solid.name
        );
    }
    assert!(problem(at(-8.5, 0.0, 2.5)).contains("pillar_1"));
    // Only the character's radius reaches into the pillar.
    assert!(problem(at(-7.8, 0.0, 2.5)).contains("pillar_1"));
    assert!(problem(at(0.0, -0.5, 26.0)).contains("floor"));
    assert!(problem(at(29.9, 0.0, 0.0)).contains("outside"));
    assert!(problem(at(40.0, 0.0, 0.0)).contains("outside"));
    assert!(problem(at(0.0, 3.0, 26.0)).contains("does not stand"));
    assert!(problem(at(f32::NAN, 0.0, 0.0)).contains("finite"));
    // Standing on top of a platform is fine.
    assert_eq!(spawn_point_problem(&map, &at(0.0, 2.0, -20.0)), None);
}

#[test]
fn a_broken_map_lists_what_to_fix() {
    let mut map = graybox_map();
    map.spawn_points.truncate(2);
    map.spawn_points.push(map.spawn_points[0]);
    let duplicate = map.pieces[0].clone();
    map.pieces.push(duplicate);
    let problems = validate_map(&map).join("\n");
    assert!(problems.contains("`floor` is used twice"), "{problems}");
    assert!(problems.contains("at least 8"), "{problems}");
    assert!(problems.contains("overlaps an earlier one"), "{problems}");
}

#[test]
fn every_pickup_spot_is_reachable_ground_and_a_bad_one_is_named() {
    let mut map = graybox_map();
    assert!(validate_map(&map).is_empty());
    assert!(map.pickup_spots.iter().any(|spot| spot.kind == "launcher"));
    map.pickup_spots[0].feet.y = 5.0;
    let problems = validate_map(&map);
    assert!(
        problems.len() == 1 && problems[0].contains(&map.pickup_spots[0].name),
        "{problems:?}"
    );
}

#[test]
fn the_crawler_city_is_valid_with_a_safe_home_city_and_a_far_placeholder_dungeon() {
    let map = crawler_city_map();
    assert_eq!(validate_map(&map), Vec::<String>::new());
    let areas = retreat_gameplay_api::MapAreas(map.areas.clone());
    let city = areas.get("city").expect("a city area");
    assert!(city.home && city.rules.safe && !city.rules.pvp);
    let dungeon = areas.get("dungeon_placeholder").expect("a dungeon area");
    assert!(!dungeon.rules.safe);
    assert!(
        dungeon.min.x - city.max.x > 400.0,
        "the areas are far apart"
    );
    let home_points = retreat_gameplay_api::MapAreas::spawn_points_in(&map.spawn_points, city);
    assert!(
        home_points.len() >= MAX_PLAYERS,
        "everyone can start in the city"
    );
    assert!(
        !retreat_gameplay_api::MapAreas::spawn_points_in(&map.spawn_points, dungeon).is_empty()
    );
    assert!(
        map.areas
            .iter()
            .all(|area| area.contains(Vec3::new(area.min.x, 0.0, area.min.y)))
    );
}

#[test]
fn a_map_with_areas_needs_every_spawn_point_inside_one_and_a_single_home() {
    let mut map = crawler_city_map();
    map.spawn_points.push(at(200.0, 0.0, 0.0));
    let problems = validate_map(&map);
    assert!(
        problems.iter().any(|p| p.contains("is in no area")),
        "{problems:?}"
    );
    let mut map = crawler_city_map();
    map.areas[1].home = true;
    let problems = validate_map(&map);
    assert!(
        problems.iter().any(|p| p.contains("2 home areas")),
        "{problems:?}"
    );
    let mut map = crawler_city_map();
    map.areas[0].rules.pvp = true;
    let problems = validate_map(&map);
    assert!(
        problems.iter().any(|p| p.contains("cannot allow PvP")),
        "{problems:?}"
    );
    let mut map = crawler_city_map();
    map.areas[1].min = Vec2::new(30.0, -10.0);
    let problems = validate_map(&map);
    assert!(
        problems.iter().any(|p| p.contains("overlap")),
        "{problems:?}"
    );
}

#[test]
fn the_crawler_city_has_every_service_spot_in_the_safe_city_and_clear_of_its_boxes() {
    let map = crawler_city_map();
    let areas = retreat_gameplay_api::MapAreas(map.areas.clone());
    let kinds: Vec<&str> = map.service_spots.iter().map(|s| s.kind.as_str()).collect();
    assert_eq!(kinds, ["town_chest", "deposit", "vendor", "market"]);
    for spot in &map.service_spots {
        let area = areas.at(spot.position).expect("in an area");
        assert!(area.rules.safe, "{} is in the safe city", spot.kind);
        for piece in &map.pieces {
            let inside = (piece.min.x..=piece.max.x).contains(&spot.position.x)
                && (piece.min.z..=piece.max.z).contains(&spot.position.z)
                && piece.max.y > 0.0;
            assert!(!inside, "{} stands inside {}", spot.kind, piece.name);
        }
    }
    for (spot, stall) in [("vendor", "vendor_stall"), ("market", "market_board")] {
        let position = map
            .service_spots
            .iter()
            .find(|s| s.kind == spot)
            .unwrap()
            .position;
        let piece = map.pieces.iter().find(|p| p.name == stall).unwrap();
        let center = (piece.min + piece.max) / 2.0;
        assert!(
            position.xz().distance(center.xz()) < 5.0,
            "the {spot} spot stands at its {stall}"
        );
    }
}

#[test]
fn the_placeholder_dungeon_has_monster_and_chest_spots_reachable_from_the_arrivals() {
    use retreat_engine_api::{NavGrid, NavGridSettings};
    let map = crawler_city_map();
    let areas = retreat_gameplay_api::MapAreas(map.areas.clone());
    let dungeon = areas.get("dungeon_placeholder").unwrap().clone();
    assert_eq!(map.monster_spots.len(), 6);
    assert_eq!(map.chest_spots.len(), 2);
    let boxes: Vec<(Vec3, Vec3)> = map.pieces.iter().map(|p| (p.min, p.max)).collect();
    let grid = NavGrid::from_boxes(
        NavGridSettings {
            min: dungeon.min,
            max: dungeon.max,
            cell: 0.5,
            floor_y: 0.0,
            agent_radius: 0.35,
            agent_height: 1.2,
            step_height: 0.35,
        },
        &boxes,
    );
    let arrival = Vec3::new(474.0, 0.0, 0.0);
    for spot in &map.monster_spots {
        assert!(
            grid.find_path(arrival, spot.feet).is_some(),
            "no path to {}",
            spot.name
        );
    }
    for spot in &map.chest_spots {
        assert!(
            grid.find_path(arrival, spot.feet).is_some(),
            "no path to {}",
            spot.name
        );
    }
    let mut bad = crawler_city_map();
    bad.monster_spots[0].feet = Vec3::new(497.5, 0.0, -11.0);
    let problems = validate_map(&bad).join("\n");
    assert!(
        problems.contains("monster spot `hall_rat_north`"),
        "{problems}"
    );
}

#[test]
fn the_city_portal_leads_into_the_dungeon_and_every_extraction_spot_is_reachable() {
    use retreat_engine_api::{NavGrid, NavGridSettings};
    let map = crawler_city_map();
    let areas = retreat_gameplay_api::MapAreas(map.areas.clone());
    assert_eq!(map.entry_portals.len(), 1);
    let portal = &map.entry_portals[0];
    assert!(
        areas.at(portal.position).unwrap().rules.safe,
        "the portal stands in the city"
    );
    assert_eq!(portal.dungeon.0, "dungeon_placeholder");
    let dungeon = areas.get("dungeon_placeholder").unwrap().clone();
    let mut arrivals = retreat_gameplay_api::MapAreas::spawn_points_in(&map.spawn_points, &dungeon);
    assert!(arrivals.len() >= 4, "spawn points in every room");
    assert_eq!(map.dungeon_entrances.len(), 1, "one fixed entrance");
    assert!(dungeon.contains(map.dungeon_entrances[0].feet));
    arrivals.push(retreat_gameplay_api::SpawnPoint {
        feet: map.dungeon_entrances[0].feet,
        yaw: map.dungeon_entrances[0].yaw,
    });
    assert_eq!(map.extraction_spots.len(), 3);
    let boxes: Vec<(Vec3, Vec3)> = map.pieces.iter().map(|p| (p.min, p.max)).collect();
    let grid = NavGrid::from_boxes(
        NavGridSettings {
            min: dungeon.min,
            max: dungeon.max,
            cell: 0.5,
            floor_y: 0.0,
            agent_radius: 0.35,
            agent_height: 1.2,
            step_height: 0.35,
        },
        &boxes,
    );
    for arrival in &arrivals {
        for spot in &map.extraction_spots {
            assert!(
                grid.find_path(arrival.feet, spot.feet).is_some(),
                "no path from {} to {}",
                arrival.feet,
                spot.name
            );
        }
    }
    let mut bad = crawler_city_map();
    bad.entry_portals[0].dungeon = retreat_gameplay_api::AreaId("nowhere".to_string());
    bad.extraction_spots[0].feet = Vec3::new(497.5, 0.0, -11.0);
    let problems = validate_map(&bad).join(
        "
",
    );
    assert!(problems.contains("leads to area `nowhere`"), "{problems}");
    assert!(
        problems.contains("extraction spot `hall_corner`"),
        "{problems}"
    );
}

/// The first city block (2026-11-29): the art-sized boxes stand inside the city, overlap no other
/// piece, and every city spawn point still reaches every service and the portal.
#[test]
fn the_first_city_block_leaves_every_city_spot_reachable() {
    use retreat_engine_api::{NavGrid, NavGridSettings};
    let map = crawler_city_map();
    let block = [
        "house_1",
        "tavern",
        "street_light_west",
        "street_light_east",
        "barrel_1",
        "barrel_2",
        "barrel_open",
        "grain_bag",
        "crate_1",
        "barrow",
        "bench",
        "well",
    ];
    for name in block {
        let box_ = piece(&map, name);
        assert!(
            box_.min.x >= -40.0 && box_.max.x <= 40.0 && box_.min.z >= -40.0 && box_.max.z <= 40.0,
            "{name} stands inside the city walls"
        );
        assert_eq!(box_.min.y, 0.0, "{name} stands on the street");
        for other in map.pieces.iter().filter(|other| other.name != name) {
            let overlap = box_.max.min(other.max) - box_.min.max(other.min);
            assert!(
                overlap.min_element() <= 1.0e-3,
                "{name} overlaps {}",
                other.name
            );
        }
    }
    let areas = retreat_gameplay_api::MapAreas(map.areas.clone());
    let city = areas.home().unwrap().clone();
    let boxes: Vec<(Vec3, Vec3)> = map.pieces.iter().map(|p| (p.min, p.max)).collect();
    let grid = NavGrid::from_boxes(
        NavGridSettings {
            min: city.min,
            max: city.max,
            cell: 0.5,
            floor_y: 0.0,
            agent_radius: 0.35,
            agent_height: 1.2,
            step_height: 0.35,
        },
        &boxes,
    );
    let targets: Vec<Vec3> = map
        .service_spots
        .iter()
        .map(|spot| spot.position)
        .chain(map.entry_portals.iter().map(|portal| portal.position))
        .collect();
    for spawn in retreat_gameplay_api::MapAreas::spawn_points_in(&map.spawn_points, &city) {
        for target in &targets {
            assert!(
                grid.find_path(spawn.feet, *target).is_some(),
                "no path from {} to {target}",
                spawn.feet
            );
        }
    }
}

/// The city kit's assembly boxes (2026-11-30): houses, towers and trees stand inside the city and
/// overlap nothing; the wall's gate and corner towers straddle the wall and touch only it; no box
/// reaches into a service's or the portal's reach; every city spawn point still reaches every
/// service and the portal.
#[test]
fn the_crawler_city_keeps_its_walks_to_every_service_and_the_portal_open() {
    use retreat_engine_api::{NavGrid, NavGridSettings};
    let map = crawler_city_map();
    let on_the_wall = [
        "city_gate",
        "city_tower_north_west",
        "city_tower_north_east",
        "city_tower_south_west",
        "city_tower_south_east",
    ];
    let inside = [
        "house_north",
        "house_west",
        "house_west_small",
        "house_east",
        "house_south_west",
        "house_south_east",
        "watch_tower",
        "bell_tower",
        "tree_north_west",
        "tree_west_yard",
        "tree_north",
        "tree_north_east",
        "tree_west_garden",
        "tree_east_square",
        "tree_south_east",
        "tree_south_east_corner",
        "tree_south_west",
        "tree_south_west_back",
        "tree_south",
        "cart_market",
        "log_pile_west",
        "cart_east",
    ];
    for name in inside.iter().chain(&on_the_wall) {
        let box_ = piece(&map, name);
        assert_eq!(box_.min.y, 0.0, "{name} stands on the ground");
        let walls_allowed = on_the_wall.contains(name);
        if !walls_allowed {
            assert!(
                box_.min.x >= -40.0
                    && box_.max.x <= 40.0
                    && box_.min.z >= -40.0
                    && box_.max.z <= 40.0,
                "{name} stands inside the city walls"
            );
        }
        for other in map.pieces.iter().filter(|other| other.name != *name) {
            if walls_allowed && other.name.starts_with("city_wall_") {
                continue;
            }
            let overlap = box_.max.min(other.max) - box_.min.max(other.min);
            assert!(
                overlap.min_element() <= 1.0e-3,
                "{name} overlaps {}",
                other.name
            );
        }
        let reaches = map
            .service_spots
            .iter()
            .map(|spot| (spot.kind.as_str(), spot.position, spot.radius))
            .chain(
                map.entry_portals
                    .iter()
                    .map(|portal| (portal.name.as_str(), portal.position, portal.radius)),
            );
        for (spot, position, radius) in reaches {
            let nearest = position.clamp(box_.min, box_.max);
            assert!(
                nearest.xz().distance(position.xz()) > radius + 1.0,
                "{name} reaches into the reach of {spot}"
            );
        }
    }
    let areas = retreat_gameplay_api::MapAreas(map.areas.clone());
    let city = areas.home().unwrap().clone();
    let boxes: Vec<(Vec3, Vec3)> = map.pieces.iter().map(|p| (p.min, p.max)).collect();
    let grid = NavGrid::from_boxes(
        NavGridSettings {
            min: city.min,
            max: city.max,
            cell: 0.5,
            floor_y: 0.0,
            agent_radius: 0.35,
            agent_height: 1.2,
            step_height: 0.35,
        },
        &boxes,
    );
    for spawn in retreat_gameplay_api::MapAreas::spawn_points_in(&map.spawn_points, &city) {
        for target in map
            .service_spots
            .iter()
            .map(|spot| spot.position)
            .chain(map.entry_portals.iter().map(|portal| portal.position))
        {
            assert!(
                grid.find_path(spawn.feet, target).is_some(),
                "no path from {} to {target}",
                spawn.feet
            );
        }
    }
}
