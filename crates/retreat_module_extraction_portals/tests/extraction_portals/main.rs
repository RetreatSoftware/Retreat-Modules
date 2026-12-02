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
    world.insert_resource(SoloPlayer(Some(PlayerId(0))));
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
        // Longer than the 4 s channel, so a portal outlives an extraction.
        lifetime_seconds: 30.0,
        ..ExtractionPortalsConfig::default()
    }
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

/// Ticks of the default 4 s channel at 64 ticks a second.
const CHANNEL_TICKS: usize = 256;

/// Presses `extraction.use` and waits out the whole channel.
fn extract(app: &mut App) {
    run(app, "extraction.use").unwrap();
    for _ in 0..CHANNEL_TICKS {
        tick(app);
    }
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
    let mut app = app(ExtractionPortalsConfig {
        lifetime_seconds: 2.0,
        ..quick(100)
    });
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
    // Walking into the portal is no longer enough.
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(app.world().get::<PhysicsTeleport>(ada).is_none());
    extract(&mut app);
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
    app.world_mut()
        .entity_mut(far)
        .insert(Transform::from_xyz(520.0, 0.9, 0.0));
    extract(&mut app);
    assert!(app.world().get::<PhysicsTeleport>(far).is_none());
    assert!(
        app.world().get::<Channel>(far).is_none(),
        "no channel when far"
    );
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    extract(&mut app);
    assert!(app.world().get::<PhysicsTeleport>(dead).is_none());
    assert!(app.world().get::<Channel>(dead).is_none());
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
    extract(&mut app);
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
    extract(&mut app);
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

/// A cancel notice and what makes it happen.
type Interruption = (&'static str, fn(&mut App, Entity));

fn channel_of(app: &App, body: Entity) -> Option<Channel> {
    app.world().get::<Channel>(body).copied()
}

#[test]
fn the_extraction_happens_only_when_the_channel_completes() {
    let mut app = app(quick(0));
    let ada = character(&mut app, 499.0);
    run(&mut app, "extraction.open_now middle").unwrap();
    run(&mut app, "extraction.use").unwrap();
    let started = channel_of(&app, ada).expect("a channel started");
    assert_eq!(started.action, ChannelAction::Extract);
    assert_eq!(started.total_ticks, CHANNEL_TICKS as u32);
    for _ in 0..CHANNEL_TICKS - 1 {
        tick(&mut app);
    }
    assert!(app.world().get::<PhysicsTeleport>(ada).is_none(), "not yet");
    assert!(channel_of(&app, ada).unwrap().fraction() > 0.99);
    tick(&mut app);
    assert!(channel_of(&app, ada).is_none());
    assert!(app.world().get::<PhysicsTeleport>(ada).is_some(), "sent");
}

#[test]
fn moving_a_hit_an_attack_or_the_portal_closing_cancel_it_and_pressing_again_too() {
    let cases: [Interruption; 5] = [
        ("Cancelled: you moved", |app, body| {
            app.world_mut()
                .entity_mut(body)
                .insert(Transform::from_xyz(500.5, 0.9, 0.0));
        }),
        ("Cancelled: you were hit", |app, body| {
            app.world_mut().write_message(HitApplied {
                target: body,
                attacker: None,
                amount: 3,
                kind: HitKind::Melee,
                blocked: false,
                remaining: 7,
            });
        }),
        ("Cancelled: you attacked", |app, body| {
            app.world_mut()
                .write_message(AttackStarted { attacker: body });
        }),
        ("Cancelled: the portal closed", |app, _| {
            run(app, "extraction.open_only west").unwrap();
        }),
        ("Cancelled", |app, _| {
            run(app, "extraction.use").unwrap();
        }),
    ];
    for (text, interrupt) in cases {
        let mut app = app(quick(0));
        let ada = character(&mut app, 499.0);
        run(&mut app, "extraction.open_now middle").unwrap();
        run(&mut app, "extraction.use").unwrap();
        for _ in 0..40 {
            tick(&mut app);
        }
        assert!(channel_of(&app, ada).is_some(), "{text}: going");
        interrupt(&mut app, ada);
        tick(&mut app);
        assert!(channel_of(&app, ada).is_none(), "{text}: cancelled");
        assert_eq!(
            app.world().get::<ChannelNotice>(ada).unwrap().text,
            text,
            "{text}"
        );
        for _ in 0..CHANNEL_TICKS {
            tick(&mut app);
        }
        assert!(
            app.world().get::<PhysicsTeleport>(ada).is_none(),
            "{text}: no trip"
        );
    }
}

#[test]
fn zero_seconds_extracts_at_the_press() {
    let mut app = app(ExtractionPortalsConfig {
        channel_seconds: 0.0,
        ..quick(0)
    });
    let ada = character(&mut app, 499.0);
    run(&mut app, "extraction.open_now middle").unwrap();
    run(&mut app, "extraction.use").unwrap();
    assert!(channel_of(&app, ada).is_none());
    assert!(app.world().get::<PhysicsTeleport>(ada).is_some());
}

#[test]
fn a_boss_death_opens_an_announced_portal_where_it_fell_for_its_own_time() {
    let mut app = app(ExtractionPortalsConfig {
        boss_portal_seconds: 2.0,
        ..quick(0)
    });
    tick(&mut app);
    let feet = Vec3::new(522.0, 0.0, 5.0);
    app.world_mut().write_message(BossDefeated {
        area: AreaId("dungeon".to_string()),
        feet,
    });
    tick(&mut app);
    assert_eq!(
        portals(&mut app),
        vec![("boss_dungeon".to_string(), feet, true)]
    );
    let text = {
        let world = app.world_mut();
        world
            .query::<&Announcement>()
            .iter(world)
            .map(|announcement| announcement.text.clone())
            .collect::<Vec<_>>()
    };
    assert_eq!(text, vec![BOSS_PORTAL_TEXT.to_string()]);
    assert!(
        retreat_engine_api::ui_text_width(BOSS_PORTAL_TEXT, 22.0)
            <= retreat_engine_api::HUD_TEXT_WIDTH
    );
    for _ in 0..130 {
        tick(&mut app);
    }
    assert!(portals(&mut app).is_empty(), "closed after its 2 s");
}

#[test]
fn a_reset_dungeon_closes_its_portals_and_no_other() {
    let mut app = app(quick(0));
    tick(&mut app);
    run(&mut app, "extraction.open_now middle").unwrap();
    tick(&mut app);
    app.world_mut().write_message(DungeonReset {
        area: AreaId("city".to_string()),
    });
    tick(&mut app);
    assert_eq!(portals(&mut app).len(), 1);
    app.world_mut().write_message(DungeonReset {
        area: AreaId("dungeon".to_string()),
    });
    tick(&mut app);
    assert!(portals(&mut app).is_empty());
}
