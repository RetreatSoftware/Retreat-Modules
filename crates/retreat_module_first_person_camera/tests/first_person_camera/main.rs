//! The first-person camera with only Bevy and the contract crates.

use bevy::prelude::*;
use retreat_engine_api::{
    CastHit, CommandRegistry, CommandResult, DrawnPose, GameCamera, PhysicsCaster, RayCast,
    ShapeCast, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_first_person_camera::FirstPersonCameraModulePlugin;

fn no_shape(_: &mut World, _: &ShapeCast) -> Option<CastHit> {
    None
}

fn no_ray(_: &mut World, _: &RayCast) -> Option<CastHit> {
    None
}

/// The module (another camera module is stood in for by its `CameraDriver`), a camera and player 0 standing with its middle at (0, 0.9, 0).
fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(PhysicsCaster {
            ray: no_ray,
            shape: no_shape,
        })
        .add_plugins(FirstPersonCameraModulePlugin);
    app.world_mut().spawn((
        Name::new("view"),
        GameCamera::looking_at(Vec3::new(0.0, 10.0, 10.0), Vec3::ZERO),
    ));
    app.world_mut().spawn((
        PlayerId(0),
        LookAngles::default(),
        Transform::from_xyz(0.0, 0.9, 0.0),
    ));
    app
}

fn run(app: &mut App, line: &str) -> CommandResult {
    run_command_line(app.world_mut(), line)
}

fn ok(app: &mut App, line: &str) {
    run(app, line).unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

/// Stands in for the engine: every player is drawn where it is.
fn draw_players(app: &mut App) {
    let world = app.world_mut();
    let mut players = world.query_filtered::<(Entity, &Transform), With<PlayerId>>();
    let found: Vec<(Entity, Transform)> = players.iter(world).map(|(e, t)| (e, *t)).collect();
    for (entity, transform) in found {
        world.entity_mut(entity).insert(DrawnPose {
            translation: transform.translation,
            rotation: transform.rotation,
        });
    }
}

fn camera(app: &mut App) -> GameCamera {
    draw_players(app);
    app.world_mut().run_schedule(Update);
    let world = app.world_mut();
    world.query::<&GameCamera>().single(world).unwrap().clone()
}

fn seen_from_eyes(app: &mut App) -> bool {
    let world = app.world_mut();
    world
        .query_filtered::<(), (With<PlayerId>, With<SeenFromEyes>)>()
        .iter(world)
        .count()
        == 1
}

#[test]
fn the_camera_sits_at_the_eyes_and_looks_along_the_look() {
    let mut app = app();
    ok(&mut app, "first_person.follow view 0");
    let placed = camera(&mut app);
    // Feet at 0, the default human's eyes 1.6 m up, 0.12 m ahead (yaw 0 looks along -Z).
    assert!(
        placed
            .position
            .abs_diff_eq(Vec3::new(0.0, 1.6, -0.12), 1.0e-5),
        "{placed:?}"
    );
    assert!((placed.target - placed.position).abs_diff_eq(Vec3::NEG_Z, 1.0e-5));
    assert!(seen_from_eyes(&mut app));
    ok(&mut app, "assert.first_person_eyes view");
}

#[test]
fn the_camera_turns_and_pitches_with_the_look_but_the_eyes_only_turn() {
    let mut app = app();
    ok(&mut app, "first_person.follow view 0");
    let look = LookAngles {
        yaw: std::f32::consts::FRAC_PI_2,
        pitch: -0.5,
    };
    let world = app.world_mut();
    let player = world
        .query_filtered::<Entity, With<PlayerId>>()
        .single(world)
        .unwrap();
    world.entity_mut(player).insert(look);
    let placed = camera(&mut app);
    // Yaw +90 degrees looks along -X; the eyes stay at 1.6 m whatever the pitch.
    assert!(
        placed
            .position
            .abs_diff_eq(Vec3::new(-0.12, 1.6, 0.0), 1.0e-5),
        "{placed:?}"
    );
    assert!((placed.target - placed.position).abs_diff_eq(view_direction(look), 1.0e-5));
}

/// What another camera module's follow command does to the camera.
fn another_module_follows(app: &mut App) {
    let world = app.world_mut();
    let view = world
        .query_filtered::<Entity, With<GameCamera>>()
        .single(world)
        .unwrap();
    world
        .entity_mut(view)
        .insert(CameraDriver("third_person_camera"));
}

#[test]
fn another_camera_module_takes_the_camera_over_and_back() {
    let mut app = app();
    ok(&mut app, "first_person.follow view 0");
    let placed = camera(&mut app);
    another_module_follows(&mut app);
    let world = app.world_mut();
    let player = world
        .query_filtered::<Entity, With<PlayerId>>()
        .single(world)
        .unwrap();
    world
        .entity_mut(player)
        .insert(Transform::from_xyz(5.0, 0.9, 0.0));
    assert_eq!(camera(&mut app), placed, "left to the other module");
    assert!(
        !seen_from_eyes(&mut app),
        "nobody is seen from the eyes any more"
    );
    assert!(run(&mut app, "assert.first_person_eyes view").is_err());
    ok(&mut app, "first_person.follow view 0");
    let eyes = camera(&mut app);
    assert!(
        eyes.position
            .abs_diff_eq(Vec3::new(5.0, 1.6, -0.12), 1.0e-5),
        "{eyes:?}"
    );
    assert!(seen_from_eyes(&mut app));
}

#[test]
fn stopping_leaves_the_camera_and_clears_the_mark() {
    let mut app = app();
    ok(&mut app, "first_person.follow view 0");
    let placed = camera(&mut app);
    ok(&mut app, "first_person.stop view");
    let world = app.world_mut();
    let player = world
        .query_filtered::<Entity, With<PlayerId>>()
        .single(world)
        .unwrap();
    world
        .entity_mut(player)
        .insert(Transform::from_xyz(5.0, 0.9, 0.0));
    assert_eq!(camera(&mut app), placed);
    assert!(!seen_from_eyes(&mut app));
    let error = run(&mut app, "first_person.follow nowhere").unwrap_err();
    assert!(
        error.to_string().contains("no camera named `nowhere`"),
        "{error}"
    );
}
