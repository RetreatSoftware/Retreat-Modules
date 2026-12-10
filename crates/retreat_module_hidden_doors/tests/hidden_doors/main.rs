//! Hidden doors with only Bevy and the contract crates: the channel opens the wall (and makes its
//! piece pass-through), interruptions cancel it, reach, the shared F, the reset, the roll and the
//! look.

use bevy::prelude::*;
use retreat_engine_api::{
    BoxVisual, CommandRegistry, CommandResult, HideVisuals, Intangible, NetInputQueue, NetZoneWide,
    PhysicsBody, PhysicsBodyKind, PhysicsShape, SimulationRng, SoundEvents, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_hidden_doors::*;

/// The wall's middle: a 1 x 3 x 4 m box standing on the floor at x 10 in the dungeon.
const WALL_AT: Vec3 = Vec3::new(10.0, 1.5, 0.0);
const WALL_HALF: Vec3 = Vec3::new(0.5, 1.5, 2.0);
/// Ticks of the 1 s channel and the 1 s roll at 64 ticks a second.
const SECOND: usize = 64;

fn secret_wall() -> HiddenDoor {
    HiddenDoor {
        piece: "secret_wall".to_string(),
        reach: 1.5,
        channel_seconds: 1.0,
        roll_direction: Vec3::Z,
        roll_distance: 4.0,
        roll_seconds: 1.0,
    }
}

fn config() -> HiddenDoorsConfig {
    HiddenDoorsConfig {
        doors: vec![secret_wall()],
        open_sound: Some(SoundCue::new("sounds/rumble.ogg", 1.0)),
        ..HiddenDoorsConfig::default()
    }
}

fn app_with(config: HiddenDoorsConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(5))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(config)
        .add_plugins(HiddenDoorsModulePlugin);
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
            min: Vec2::splat(-40.0) - Vec2::X * 100.0,
            max: Vec2::new(-60.0, 40.0),
            home: true,
        },
        Area {
            id: AreaId("dungeon".to_string()),
            name: "Dungeon".to_string(),
            rules: rules(false),
            min: Vec2::splat(-40.0),
            max: Vec2::splat(40.0),
            home: false,
        },
    ]));
    // The map piece, as the arena module makes it.
    world.spawn((
        Name::new(piece_entity_name("secret_wall")),
        PhysicsBody {
            kind: PhysicsBodyKind::Fixed,
            shape: PhysicsShape::Cuboid {
                half_extents: WALL_HALF,
            },
            shape_offset: Vec3::ZERO,
        },
        Transform::from_translation(WALL_AT),
        Visibility::default(),
    ));
    tick(&mut app);
    app
}

fn app() -> App {
    app_with(config())
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn ticks(app: &mut App, count: usize) {
    for _ in 0..count {
        tick(app);
    }
}

fn run(app: &mut App, line: &str) -> CommandResult {
    run_command_line(app.world_mut(), line)
}

/// A character standing with its feet at `feet`.
fn character(app: &mut App, feet: Vec3) -> Entity {
    let center = CharacterSize::default().center(feet);
    app.world_mut()
        .spawn((
            PlayerId(0),
            Name::new("ada"),
            Transform::from_translation(center),
            LookAngles::default(),
        ))
        .id()
}

/// Feet 0.8 m west of the wall's west face (x 9.5).
const NEAR: Vec3 = Vec3::new(8.7, 0.0, 0.5);

fn door_state(app: &mut App) -> HiddenDoorState {
    let world = app.world_mut();
    world
        .query::<&HiddenDoorState>()
        .single(world)
        .expect("one door")
        .clone()
}

fn piece(app: &mut App) -> Entity {
    let world = app.world_mut();
    let name = piece_entity_name("secret_wall");
    world
        .query::<(Entity, &Name)>()
        .iter(world)
        .find(|(_, found)| found.as_str() == name)
        .expect("the piece")
        .0
}

fn is_intangible(app: &mut App) -> bool {
    let piece = piece(app);
    app.world().get::<Intangible>(piece).is_some()
}

fn notice(app: &App, body: Entity) -> Option<String> {
    app.world()
        .get::<ChannelNotice>(body)
        .map(|notice| notice.text.clone())
}

#[test]
fn the_door_entity_appears_with_the_piece_and_is_sent_to_the_whole_dungeon() {
    let mut app = app();
    let world = app.world_mut();
    let (name, state, zone_wide) = world
        .query::<(&Name, &HiddenDoorState, Has<NetZoneWide>)>()
        .single(world)
        .map(|(name, state, zone)| (name.to_string(), state.clone(), zone))
        .expect("one door");
    assert_eq!(name, "hidden_door_secret_wall");
    assert_eq!(door_entity_name("secret_wall"), name);
    assert!(!state.open);
    assert!(zone_wide);
    run(&mut app, "assert.door secret_wall closed").unwrap();
    assert!(!is_intangible(&mut app));
}

#[test]
fn a_completed_channel_opens_the_door_and_makes_its_piece_pass_through() {
    let mut app = app();
    let ada = character(&mut app, NEAR);
    run(&mut app, "door.use").unwrap();
    let channel = *app.world().get::<Channel>(ada).expect("channeling");
    assert_eq!(channel.action, ChannelAction::OpenDoor);
    assert_eq!(channel.action.label(), "Opening the wall");
    ticks(&mut app, SECOND - 1);
    assert!(!door_state(&mut app).open, "not before the channel ends");
    assert!(!is_intangible(&mut app));
    tick(&mut app);
    assert!(app.world().get::<Channel>(ada).is_none());
    let state = door_state(&mut app);
    assert!(state.open);
    assert_eq!(state.opened, 1);
    assert!(
        is_intangible(&mut app),
        "the passage is free in the same tick"
    );
    run(&mut app, "assert.door secret_wall open").unwrap();
    assert!(run(&mut app, "assert.door_rolled secret_wall 1").is_err());
    ticks(&mut app, SECOND);
    run(&mut app, "assert.door_rolled secret_wall 1").unwrap();
    // The opening is heard once at the wall (the first sight of the door was silent).
    let sounds = &app.world().resource::<SoundEvents>().requests;
    assert_eq!(sounds.len(), 1, "{sounds:?}");
    assert_eq!(sounds[0].id, "hidden_door/secret_wall/1");
    assert_eq!(sounds[0].at.expect("positional").position, WALL_AT);
}

#[test]
fn moving_a_hit_an_attack_or_pressing_again_cancels_with_a_notice() {
    type Interrupt = fn(&mut App, Entity);
    let cases: [(&str, Interrupt); 4] = [
        ("Cancelled: you moved", |app, body| {
            app.world_mut()
                .get_mut::<Transform>(body)
                .unwrap()
                .translation
                .x -= 1.0;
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
        ("Cancelled", |app, _| {
            run(app, "door.use").unwrap();
        }),
    ];
    for (expected, interrupt) in cases {
        let mut app = app();
        let ada = character(&mut app, NEAR);
        run(&mut app, "door.use").unwrap();
        ticks(&mut app, 10);
        interrupt(&mut app, ada);
        tick(&mut app);
        assert!(app.world().get::<Channel>(ada).is_none(), "{expected}");
        assert_eq!(notice(&app, ada).as_deref(), Some(expected));
        ticks(&mut app, SECOND);
        assert!(!door_state(&mut app).open, "{expected}: no effect");
        assert!(!is_intangible(&mut app));
    }
}

#[test]
fn a_door_opened_by_someone_else_meanwhile_cancels_the_channel() {
    let mut app = app();
    let ada = character(&mut app, NEAR);
    run(&mut app, "door.use").unwrap();
    tick(&mut app);
    run(&mut app, "door.open_now secret_wall").unwrap();
    tick(&mut app);
    assert!(app.world().get::<Channel>(ada).is_none());
    assert_eq!(notice(&app, ada).as_deref(), Some("Cancelled: it is open"));
    assert_eq!(door_state(&mut app).opened, 1, "opened once");
}

#[test]
fn out_of_reach_or_with_no_door_near_f_does_nothing_and_says_nothing() {
    // Too far beside the wall, on a floor above it, and with no doors at all.
    for (config, feet) in [
        (config(), Vec3::new(7.0, 0.0, 0.0)),
        (config(), Vec3::new(9.0, 3.5, 0.0)),
        (HiddenDoorsConfig::default(), NEAR),
    ] {
        let mut app = app_with(config);
        let ada = character(&mut app, feet);
        run(&mut app, "door.use").expect("silent: F is shared with other modules");
        ticks(&mut app, SECOND + 2);
        assert!(app.world().get::<Channel>(ada).is_none(), "{feet}");
        assert!(notice(&app, ada).is_none(), "{feet}");
    }
}

#[test]
fn another_modules_channel_is_left_alone() {
    let mut app = app();
    let ada = character(&mut app, NEAR);
    app.world_mut()
        .entity_mut(ada)
        .insert(Channel::start(ChannelAction::OpenLoot, 100, NEAR));
    run(&mut app, "door.use").unwrap();
    let channel = app.world().get::<Channel>(ada).expect("still the loot one");
    assert_eq!(channel.action, ChannelAction::OpenLoot);
    assert!(notice(&app, ada).is_none());
}

#[test]
fn a_reset_of_the_doors_dungeon_closes_it_again() {
    let mut app = app();
    run(&mut app, "door.open_now secret_wall").unwrap();
    ticks(&mut app, 2);
    assert!(is_intangible(&mut app));
    app.world_mut().write_message(DungeonReset {
        area: AreaId("city".to_string()),
    });
    tick(&mut app);
    assert!(door_state(&mut app).open, "another area's reset");
    app.world_mut().write_message(DungeonReset {
        area: AreaId("dungeon".to_string()),
    });
    tick(&mut app);
    let state = door_state(&mut app);
    assert!(!state.open);
    assert_eq!(state.roll_ticks, 0);
    assert!(!is_intangible(&mut app), "solid again");
    run(&mut app, "assert.door secret_wall closed").unwrap();
    // It can be opened again, and that is a new opening.
    run(&mut app, "door.open_now secret_wall").unwrap();
    assert_eq!(door_state(&mut app).opened, 2);
}

#[test]
fn close_now_and_the_commands_name_the_known_doors() {
    let mut app = app();
    run(&mut app, "door.open_now secret_wall").unwrap();
    tick(&mut app);
    run(&mut app, "door.close_now secret_wall").unwrap();
    tick(&mut app);
    assert!(!is_intangible(&mut app));
    let error = run(&mut app, "door.open_now nowhere")
        .unwrap_err()
        .to_string();
    assert!(error.contains("secret_wall"), "{error}");
    let error = run(&mut app, "assert.door secret_wall ajar")
        .unwrap_err()
        .to_string();
    assert!(error.contains("open"), "{error}");
}

#[test]
fn a_client_sends_door_use_to_the_server_and_does_nothing_itself() {
    let mut app = app();
    let ada = character(&mut app, NEAR);
    app.world_mut().resource_mut::<NetInputQueue>().accepting = true;
    run(&mut app, "door.use").unwrap();
    assert!(app.world().get::<Channel>(ada).is_none());
    let queue = app.world().resource::<NetInputQueue>();
    assert!(
        format!("{queue:?}").contains("door.use"),
        "the line goes to the server: {queue:?}"
    );
}

#[test]
fn the_look_rolls_aside_while_the_piece_is_hidden_and_comes_back_when_closed() {
    let mut app = app();
    app.update();
    let look_name = door_look_name("secret_wall");
    assert_eq!(look_name, "hidden_door_secret_wall/look");
    let look = {
        let world = app.world_mut();
        world
            .query::<(Entity, &Name)>()
            .iter(world)
            .find(|(_, name)| name.as_str() == look_name)
            .expect("the look")
            .0
    };
    let piece = piece(&mut app);
    assert!(app.world().get::<HideVisuals>(look).is_some(), "closed");
    assert!(app.world().get::<HideVisuals>(piece).is_none());
    let size = app.world().get::<BoxVisual>(look).expect("a box").size;
    assert_eq!(size, WALL_HALF * 2.0);
    run(&mut app, "door.open_now secret_wall").unwrap();
    ticks(&mut app, SECOND + 1);
    app.update();
    assert!(app.world().get::<HideVisuals>(look).is_none(), "open");
    assert!(app.world().get::<HideVisuals>(piece).is_some());
    let at = *app.world().get::<Transform>(look).unwrap();
    assert!(
        (at.translation - (WALL_AT + Vec3::Z * 4.0)).length() < 1e-4,
        "rolled 4 m along +Z: {}",
        at.translation
    );
    run(&mut app, "door.close_now secret_wall").unwrap();
    tick(&mut app);
    app.update();
    assert!(app.world().get::<HideVisuals>(look).is_some());
    assert!(app.world().get::<HideVisuals>(piece).is_none());
}

#[test]
fn the_roll_pose_eases_along_the_direction_and_turns_like_a_wheel() {
    let start = roll_pose(0.0, Vec3::X, 4.0, 2.0);
    assert_eq!(start.offset, Vec3::ZERO);
    assert_eq!(start.angle, 0.0);
    let half = roll_pose(0.5, Vec3::X, 4.0, 2.0);
    assert!(
        (half.offset - Vec3::X * 2.0).length() < 1e-5,
        "smoothstep(0.5) = 0.5"
    );
    assert!((half.angle - 1.0).abs() < 1e-5);
    let early = roll_pose(0.1, Vec3::X, 4.0, 2.0);
    assert!(early.offset.x < 0.4, "eased: slow at the start");
    let end = roll_pose(1.5, Vec3::X, 4.0, 2.0);
    assert!((end.offset - Vec3::X * 4.0).length() < 1e-5, "clamped");
    assert!((end.angle - 2.0).abs() < 1e-5, "distance / radius");
    // Rolling forward: the top of the wheel moves ahead along the direction.
    let top = end.rotation() * Vec3::Y;
    assert!(top.x > 0.5, "{top}");
    assert!(end.axis.y.abs() < 1e-6, "a horizontal axis");
    assert_eq!(
        roll_pose(1.0, Vec3::Z, 4.0, 0.0).angle,
        0.0,
        "no radius: no turn"
    );
}

#[test]
fn reach_is_measured_from_the_pieces_footprint_and_height() {
    let wall = Transform::from_translation(WALL_AT);
    let distance = |feet: Vec3| distance_to_piece(&wall, WALL_HALF, feet, 1.5);
    assert_eq!(distance(Vec3::new(9.0, 0.0, 0.0)), Some(0.5));
    assert_eq!(distance(Vec3::new(10.0, 0.0, 0.0)), Some(0.0), "inside");
    let corner = distance(Vec3::new(8.5, 0.0, 3.0)).unwrap();
    assert!((corner - 2f32.sqrt()).abs() < 1e-5);
    assert_eq!(distance(Vec3::new(9.0, 3.5, 0.0)), None, "above its top");
    assert_eq!(distance(Vec3::new(9.0, -2.0, 0.0)), None, "far below");
}

#[test]
#[should_panic(expected = "roll_direction")]
fn a_vertical_roll_direction_is_refused_at_startup() {
    let _ = app_with(HiddenDoorsConfig {
        doors: vec![HiddenDoor {
            roll_direction: Vec3::Y,
            ..secret_wall()
        }],
        ..config()
    });
}

#[test]
#[should_panic(expected = "listed twice")]
fn a_door_listed_twice_is_refused_at_startup() {
    let _ = app_with(HiddenDoorsConfig {
        doors: vec![secret_wall(), secret_wall()],
        ..config()
    });
}
