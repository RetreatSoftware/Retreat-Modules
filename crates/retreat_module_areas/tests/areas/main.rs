//! The areas module with only Bevy and the contract crates. With the real engine it is checked in
//! the crawler testbed (Dungeon-Crawler).

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, CommandResult, PhysicsTeleport, run_command_line};
use retreat_gameplay_api::*;
use retreat_module_areas::*;

fn rules(safe: bool) -> AreaRules {
    AreaRules {
        safe,
        pvp: !safe,
        tier: u32::from(!safe),
        max_entry_level: None,
    }
}

fn areas() -> MapAreas {
    MapAreas(vec![
        Area {
            id: AreaId("city".to_string()),
            name: "City".to_string(),
            rules: rules(true),
            min: Vec2::splat(-10.0),
            max: Vec2::splat(10.0),
            home: true,
        },
        Area {
            id: AreaId("cave".to_string()),
            name: "Cave".to_string(),
            rules: rules(false),
            min: Vec2::new(90.0, -10.0),
            max: Vec2::new(110.0, 10.0),
            home: false,
        },
    ])
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .add_plugins(AreasModulePlugin);
    app.insert_resource(areas());
    app.world_mut().resource_mut::<SpawnPoints>().0 = vec![
        SpawnPoint {
            feet: Vec3::new(0.0, 0.0, 5.0),
            yaw: 0.0,
        },
        SpawnPoint {
            feet: Vec3::new(100.0, 0.0, 0.0),
            yaw: 1.0,
        },
    ];
    app
}

fn character(app: &mut App, id: u32, feet: Vec3) -> Entity {
    let size = *app.world().resource::<CharacterSize>();
    app.world_mut()
        .spawn((
            Name::new(player_entity_name(PlayerId(id))),
            PlayerId(id),
            LookAngles::default(),
            Transform::from_translation(size.center(feet)),
        ))
        .id()
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn run(app: &mut App, line: &str) -> CommandResult {
    run_command_line(app.world_mut(), line)
}

#[test]
fn the_area_is_where_the_character_stands_else_the_last_one_else_home() {
    let areas = areas();
    let cave = AreaId("cave".to_string());
    assert_eq!(
        area_for(&areas, Vec3::new(1.0, 0.0, 1.0), None)
            .unwrap()
            .id
            .0,
        "city"
    );
    assert_eq!(
        area_for(&areas, Vec3::new(95.0, 3.0, 0.0), None)
            .unwrap()
            .id
            .0,
        "cave"
    );
    assert_eq!(
        area_for(&areas, Vec3::new(50.0, -20.0, 0.0), Some(&cave))
            .unwrap()
            .id
            .0,
        "cave",
        "between areas a character keeps its area"
    );
    assert_eq!(
        area_for(&areas, Vec3::new(50.0, 0.0, 0.0), None)
            .unwrap()
            .id
            .0,
        "city"
    );
    assert!(area_for(&MapAreas::default(), Vec3::ZERO, None).is_none());
}

#[test]
fn every_character_gets_exactly_one_area() {
    let mut app = app();
    let in_city = character(&mut app, 1, Vec3::new(2.0, 0.0, 2.0));
    let in_cave = character(&mut app, 2, Vec3::new(100.0, 0.0, 3.0));
    tick(&mut app);
    tick(&mut app);
    assert_eq!(app.world().get::<InArea>(in_city).unwrap().0.0, "city");
    assert_eq!(app.world().get::<InArea>(in_cave).unwrap().0.0, "cave");
    run(&mut app, "assert.area 2 cave").unwrap();
    let error = run(&mut app, "assert.area 1 cave").unwrap_err().to_string();
    assert!(
        error.contains("is in area `city`, expected `cave`"),
        "{error}"
    );
}

#[test]
fn moving_puts_the_character_at_a_spawn_point_of_the_other_area() {
    let mut app = app();
    let body = character(&mut app, 1, Vec3::new(2.0, 0.0, 2.0));
    tick(&mut app);
    run(&mut app, "areas.move 1 cave").unwrap();
    let size = *app.world().resource::<CharacterSize>();
    let teleport = app
        .world()
        .get::<PhysicsTeleport>(body)
        .expect("teleported");
    assert_eq!(teleport.0, size.center(Vec3::new(100.0, 0.0, 0.0)));
    assert_eq!(app.world().get::<InArea>(body).unwrap().0.0, "cave");
    assert_eq!(app.world().get::<LookAngles>(body).unwrap().yaw, 1.0);
    // The physics step has not moved the body yet; the pending teleport already counts.
    tick(&mut app);
    run(&mut app, "assert.area 1 cave").unwrap();
    let error = run(&mut app, "areas.move 1 moon").unwrap_err().to_string();
    assert!(
        error.contains("no area `moon`; areas: city, cave"),
        "{error}"
    );
    let error = run(&mut app, "areas.move 9 city").unwrap_err().to_string();
    assert!(error.contains("player 9 has no character"), "{error}");
    run(&mut app, "areas.list").unwrap();
}

#[test]
fn everything_in_the_world_gets_its_area_as_interest_zone_and_players_are_viewers() {
    let mut app = app();
    let ada = character(&mut app, 0, Vec3::new(100.0, 0.0, 0.0));
    let loot = app
        .world_mut()
        .spawn((
            Name::new("loot_a"),
            retreat_engine_api::NetPose::at(Vec3::new(1.0, 0.0, 1.0)),
            Transform::from_xyz(1.0, 0.0, 1.0),
        ))
        .id();
    app.world_mut().run_schedule(FixedUpdate);
    let world = app.world();
    assert_eq!(
        world
            .get::<retreat_engine_api::NetInterestZone>(ada)
            .map(|zone| zone.0.as_str()),
        Some("cave")
    );
    assert_eq!(
        world.get::<retreat_engine_api::NetViewer>(ada),
        Some(&retreat_engine_api::NetViewer { client_id: 0 })
    );
    assert_eq!(
        world
            .get::<retreat_engine_api::NetInterestZone>(loot)
            .map(|zone| zone.0.as_str()),
        Some("city")
    );
    assert_eq!(
        world.resource::<retreat_engine_api::NetInterestRadius>().0,
        Some(60.0)
    );
}

fn zones_app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(AreasConfig {
            unload_unneeded_areas: true,
            ..AreasConfig::default()
        })
        .add_plugins(AreasModulePlugin);
    app.insert_resource(areas());
    app
}

fn floor(app: &mut App, name: &str, at: Vec3) -> Entity {
    app.world_mut()
        .spawn((
            Name::new(name.to_string()),
            Transform::from_translation(at),
            retreat_engine_api::PhysicsBody {
                kind: retreat_engine_api::PhysicsBodyKind::Fixed,
                shape: retreat_engine_api::PhysicsShape::Cuboid {
                    half_extents: Vec3::new(10.0, 0.5, 10.0),
                },
                shape_offset: Vec3::ZERO,
            },
        ))
        .id()
}

fn zone_of(app: &App, entity: Entity) -> Option<String> {
    app.world()
        .get::<retreat_engine_api::MapZone>(entity)
        .map(|zone| zone.0.clone())
}

fn active(app: &App) -> retreat_engine_api::ActiveMapZones {
    app.world()
        .resource::<retreat_engine_api::ActiveMapZones>()
        .clone()
}

#[test]
fn fixed_pieces_inside_an_area_get_its_zone_and_pieces_outside_stay_untagged() {
    let mut app = zones_app();
    let city_floor = floor(&mut app, "city_floor", Vec3::new(0.0, -0.5, 0.0));
    let cave_floor = floor(&mut app, "cave_floor", Vec3::new(100.0, -0.5, 0.0));
    let road = floor(&mut app, "road", Vec3::new(50.0, -0.5, 0.0));
    tick(&mut app);
    assert_eq!(zone_of(&app, city_floor).as_deref(), Some("city"));
    assert_eq!(zone_of(&app, cave_floor).as_deref(), Some("cave"));
    assert_eq!(zone_of(&app, road), None);
}

#[test]
fn where_the_game_is_decided_home_and_every_characters_area_are_needed() {
    let mut app = zones_app();
    tick(&mut app);
    assert_eq!(
        active(&app),
        retreat_engine_api::ActiveMapZones::only(["city"])
    );
    let hero = character(&mut app, 1, Vec3::new(0.0, 0.0, 0.0));
    tick(&mut app);
    assert_eq!(
        active(&app),
        retreat_engine_api::ActiveMapZones::only(["city"])
    );
    // A pending teleport into the cave needs the cave in the same tick (its floor is there for
    // the arrival).
    app.world_mut()
        .entity_mut(hero)
        .insert(PhysicsTeleport(Vec3::new(100.0, 0.9, 0.0)));
    tick(&mut app);
    assert_eq!(
        active(&app),
        retreat_engine_api::ActiveMapZones::only(["cave", "city"])
    );
}

#[test]
fn turning_zones_off_leaves_every_piece_present() {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .add_plugins(AreasModulePlugin);
    app.insert_resource(areas());
    let cave_floor = floor(&mut app, "cave_floor", Vec3::new(100.0, -0.5, 0.0));
    tick(&mut app);
    assert_eq!(zone_of(&app, cave_floor), None);
}

// The pure rule of which areas a machine needs (`src/zones.rs`).

fn set_of(names: &[&str]) -> std::collections::BTreeSet<String> {
    names.iter().map(|name| name.to_string()).collect()
}

#[test]
fn needed_areas_the_authority_needs_home_every_character_and_every_moving_body() {
    let needed = needed_areas(
        ZoneRole::Authority,
        Some("city"),
        None,
        ["dungeon_e1", "city", "dungeon_e1"],
        ["dungeon_d2"],
    );
    assert_eq!(needed, set_of(&["city", "dungeon_d2", "dungeon_e1"]));
}

#[test]
fn needed_areas_an_empty_world_still_keeps_the_home_area_where_everyone_arrives() {
    let needed = needed_areas(ZoneRole::Authority, Some("city"), None, [], []);
    assert_eq!(needed, set_of(&["city"]));
}

#[test]
fn needed_areas_a_client_needs_only_its_own_characters_area() {
    let needed = needed_areas(
        ZoneRole::Client,
        Some("city"),
        Some("dungeon_e1"),
        ["city", "dungeon_e1", "dungeon_d1"],
        ["dungeon_s2"],
    );
    assert_eq!(needed, set_of(&["dungeon_e1"]));
}

#[test]
fn needed_areas_a_client_without_a_character_needs_the_home_area() {
    let needed = needed_areas(ZoneRole::Client, Some("city"), None, [], []);
    assert_eq!(needed, set_of(&["city"]));
}

#[test]
fn needed_areas_a_map_without_a_home_and_nobody_in_it_needs_nothing() {
    assert!(needed_areas(ZoneRole::Client, None, None, [], []).is_empty());
    assert!(needed_areas(ZoneRole::Authority, None, None, [], []).is_empty());
}
