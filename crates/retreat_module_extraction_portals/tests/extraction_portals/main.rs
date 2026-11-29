//! Extraction portals with only Bevy and the contract crates: opening by chance at free spots (or
//! never), at most so many per area, a lifetime, and reaching one is a return to the city.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, CommandResult, NetPose, NetZoneWide, PhysicsTeleport, RemoveNetEntity,
    RetiredEntity, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_extraction_portals::*;

fn app_with(config: ExtractionPortalsConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(5))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(config)
        .add_plugins(ExtractionPortalsModulePlugin);
    let world = app.world_mut();
    let rules = |safe: bool| AreaRules {
        safe,
        pvp: !safe,
        tier: u32::from(!safe),
        max_entry_level: None,
    };
    world.insert_resource(MapAreas(vec![
        Area {
            id: AreaId("city".to_string()),
            name: "City".to_string(),
            rules: rules(true),
            min: Vec2::splat(-40.0),
            max: Vec2::splat(40.0),
            home: true,
        },
        Area {
            id: AreaId("dungeon".to_string()),
            name: "Dungeon".to_string(),
            rules: rules(false),
            min: Vec2::new(460.0, -40.0),
            max: Vec2::new(540.0, 40.0),
            home: false,
        },
    ]));
    world.insert_resource(SpawnPoints(vec![SpawnPoint {
        feet: Vec3::new(0.0, 0.0, 8.0),
        yaw: 0.0,
    }]));
    world.insert_resource(ExtractionSpots(
        [("west", 470.0), ("middle", 500.0), ("east", 530.0)]
            .map(|(name, x)| ExtractionSpot {
                name: name.to_string(),
                feet: Vec3::new(x, 0.0, 0.0),
            })
            .to_vec(),
    ));
    app
}

fn app(config: ExtractionPortalsConfig) -> App {
    app_with(config)
}

fn quick(chance: u32) -> ExtractionPortalsConfig {
    ExtractionPortalsConfig {
        check_seconds: 1.0,
        open_chance_percent: chance,
        lifetime_seconds: 2.0,
        ..ExtractionPortalsConfig::default()
    }
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn run(app: &mut App, line: &str) -> CommandResult {
    run_command_line(app.world_mut(), line)
}

fn portals(app: &mut App) -> Vec<(String, Vec3, bool)> {
    let world = app.world_mut();
    world
        .query_filtered::<(&ExtractionPortal, &NetPose, &MapMarker, Has<NetZoneWide>), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .map(|(portal, pose, marker, zone_wide)| {
            assert_eq!(marker.kind, MarkerKind::ExtractionPortal);
            (portal.spot.clone(), pose.translation, zone_wide)
        })
        .collect()
}

fn character(app: &mut App, x: f32) -> Entity {
    app.world_mut()
        .spawn((
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
            Name::new("ada"),
            Transform::from_xyz(x, 0.9, 0.0),
            InArea(AreaId("dungeon".to_string())),
            LookAngles::default(),
        ))
        .id()
}

#[test]
fn a_sure_chance_opens_one_portal_per_area_at_a_spot_and_it_closes_after_its_time() {
    let mut app = app(quick(100));
    for _ in 0..64 {
        tick(&mut app);
    }
    let open = portals(&mut app);
    assert_eq!(open.len(), 1, "at most one per area");
    assert!(["west", "middle", "east"].contains(&open[0].0.as_str()));
    assert!(
        open[0].2,
        "announced to the whole dungeon by default (decided with the user)"
    );
    for _ in 0..64 {
        tick(&mut app);
    }
    assert_eq!(portals(&mut app).len(), 1, "still one while it lives");
    for _ in 0..80 {
        tick(&mut app);
    }
    // It closed after 2 s, and the next check may open another; never two at once.
    assert!(portals(&mut app).len() <= 1);
}

#[test]
fn with_no_chance_there_is_never_a_portal() {
    let mut app = app(quick(0));
    for _ in 0..640 {
        tick(&mut app);
    }
    assert!(portals(&mut app).is_empty());
}

#[test]
fn reaching_an_open_portal_returns_to_the_city_with_everything() {
    let mut app = app(quick(0));
    let ada = character(&mut app, 499.0);
    run(&mut app, "extraction.open_now middle").unwrap();
    run(&mut app, "assert.extraction_portals 1").unwrap();
    tick(&mut app);
    let world = app.world();
    let to = world.get::<PhysicsTeleport>(ada).expect("extracted").0;
    assert_eq!(to - Vec3::Y * 0.9, Vec3::new(0.0, 0.0, 8.0));
    assert_eq!(world.get::<InArea>(ada).unwrap().0.0, "city");
}

#[test]
fn the_dead_and_the_far_do_not_extract() {
    let mut app = app(quick(0));
    let far = character(&mut app, 520.0);
    run(&mut app, "extraction.open_now middle").unwrap();
    let dead = app
        .world_mut()
        .spawn((
            PlayerId(1),
            PlayingCharacter {
                id: CharacterId("bob-1".to_string()),
                name: "Bob".to_string(),
                account: AccountId("bob".to_string()),
            },
            Transform::from_xyz(500.0, 0.9, 0.0),
            Health::full(10),
        ))
        .id();
    let mut health = Health::full(10);
    health.apply_damage(10);
    app.world_mut().entity_mut(dead).insert(health);
    tick(&mut app);
    assert!(app.world().get::<PhysicsTeleport>(far).is_none());
    assert!(app.world().get::<PhysicsTeleport>(dead).is_none());
    let error = run(&mut app, "extraction.open_now nowhere").unwrap_err();
    assert!(
        error.to_string().contains("spots: west, middle, east"),
        "{error}"
    );
    let twice = run(&mut app, "extraction.open_now middle").unwrap_err();
    assert!(twice.to_string().contains("already open"), "{twice}");
}

#[test]
fn announced_portals_reach_the_whole_dungeon_unless_turned_off() {
    let mut app = app(quick(0));
    run(&mut app, "extraction.open_now east").unwrap();
    let open = portals(&mut app);
    assert!(open[0].2, "zone-wide");
    let world = app.world_mut();
    let announcements = world.query::<&Announcement>().iter(world).count();
    assert_eq!(announcements, 1);
    let mut quiet = app_with(ExtractionPortalsConfig {
        announced: false,
        ..quick(0)
    });
    run(&mut quiet, "extraction.open_now east").unwrap();
    assert!(!portals(&mut quiet)[0].2, "found by exploring");
}

/// Crawler phase 6: `extraction.open_only` leaves exactly one portal, at the spot asked for.
#[test]
fn open_only_closes_the_others_and_keeps_one_already_at_the_spot() {
    let mut app = app(quick(0));
    run(&mut app, "extraction.open_now west").unwrap();
    run(&mut app, "extraction.open_now east").unwrap();
    tick(&mut app);
    run(&mut app, "extraction.open_only middle").unwrap();
    tick(&mut app);
    run(&mut app, "assert.extraction_portals 1").unwrap();
    run(&mut app, "extraction.open_only middle").unwrap();
    tick(&mut app);
    run(&mut app, "assert.extraction_portals 1").unwrap();
    let error = run(&mut app, "extraction.open_only nowhere").unwrap_err();
    assert!(
        error.to_string().contains("extraction.open_only"),
        "{error}"
    );
    assert!(
        error.to_string().contains("spots: west, middle, east"),
        "{error}"
    );
}

/// The sound ids and places asked for since the last call.
fn heard(app: &mut App) -> Vec<(String, Option<Vec3>)> {
    std::mem::take(
        &mut app
            .world_mut()
            .resource_mut::<retreat_engine_api::SoundEvents>()
            .requests,
    )
    .into_iter()
    .map(|event| (event.id, event.at.map(|at| at.position)))
    .collect()
}

/// Crawler phase 6: an extraction is heard once, where the character arrives in the city.
#[test]
fn an_extraction_is_heard_once_where_the_character_arrives() {
    let mut app = app(ExtractionPortalsConfig {
        extraction_sound: Some(SoundCue::new("sounds/extraction.wav", 0.5)),
        ..quick(0)
    });
    let ada = character(&mut app, 520.0);
    tick(&mut app);
    tick(&mut app);
    assert!(heard(&mut app).is_empty());
    run(&mut app, "extraction.open_now middle").unwrap();
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(500.0, 0.9, 0.0));
    tick(&mut app);
    assert_eq!(
        heard(&mut app),
        [(
            "extraction/ada/1".to_string(),
            Some(Vec3::new(0.0, 0.0, 8.0))
        )]
    );
    // In the city now: nothing repeats.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(0.0, 0.9, 8.0))
        .remove::<PhysicsTeleport>();
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty());
}

#[test]
fn extractions_are_silent_by_default() {
    let mut app = app(quick(0));
    let ada = character(&mut app, 499.0);
    tick(&mut app);
    run(&mut app, "extraction.open_now middle").unwrap();
    tick(&mut app);
    assert_eq!(app.world().get::<Extractions>(ada).unwrap().count, 1);
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid ExtractionPortalsConfig: extraction_sound")]
fn a_too_loud_extraction_names_its_field() {
    let _ = app(ExtractionPortalsConfig {
        extraction_sound: Some(SoundCue::new("sounds/extraction.wav", 99.0)),
        ..quick(0)
    });
}
