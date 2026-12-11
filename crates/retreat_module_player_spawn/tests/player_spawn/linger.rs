//! The disconnect linger (crawler phase 4): a body left in a dungeon stays a while, vulnerable; logging
//! in takes it back; surviving the linger is a safe extraction to the city.

use super::*;
use retreat_module_player_spawn::LINGERING_PLAYER_BASE;

/// The city plus a dangerous dungeon east of it.
fn with_dungeon(app: &mut App) {
    let mut areas = city();
    areas.0.push(Area {
        id: AreaId("dungeon".to_string()),
        name: "Dungeon".to_string(),
        rules: AreaRules {
            safe: false,
            pvp: true,
            tier: 1,
            max_entry_level: None,
        },
        min: Vec2::new(100.0, -30.0),
        max: Vec2::new(160.0, 30.0),
        home: false,
    });
    app.insert_resource(areas);
    // Two seconds of linger at 64 ticks a second.
    app.insert_resource(Time::<Fixed>::from_hz(64.0));
    app.world_mut()
        .resource_mut::<PlayerSpawnConfig>()
        .linger_seconds = 2.0;
}

/// Bob plays and stands in the dungeon at (130, 0, 5).
fn bob_in_the_dungeon(app: &mut App) -> Entity {
    with_dungeon(app);
    enter(app, 3);
    let bob = body(app);
    app.world_mut().entity_mut(bob).insert((
        Transform::from_translation(Vec3::new(130.0, 0.9, 5.0)),
        InArea(AreaId("dungeon".to_string())),
    ));
    bob
}

fn leave(app: &mut App, client: u32) {
    app.world_mut()
        .write_message(NetClientLeft { client_id: client });
    tick(app);
}

#[test]
fn a_body_left_in_a_dungeon_lingers_and_logging_in_takes_it_back() {
    let mut app = crawler_app();
    let bob = bob_in_the_dungeon(&mut app);
    leave(&mut app, 3);
    let world = app.world();
    assert!(
        world.get::<RemovePhysicsBody>(bob).is_none(),
        "the body stays"
    );
    assert!(world.get::<Lingering>(bob).is_some());
    assert!(
        world.get::<PlayerId>(bob).unwrap().0 >= LINGERING_PLAYER_BASE,
        "no client plays it meanwhile"
    );
    assert_eq!(
        saved(&app).unwrap()["feet"],
        json!([130.0, 0.0, 5.0]),
        "saved where it stands"
    );
    // The player comes back (a new connection) and plays Bob again: the same body, where it stands.
    enter(&mut app, 7);
    let world = app.world();
    assert_eq!(*world.get::<PlayerId>(bob).unwrap(), PlayerId(7));
    assert!(world.get::<Lingering>(bob).is_none());
    assert_eq!(
        world.get::<Transform>(bob).unwrap().translation,
        Vec3::new(130.0, 0.9, 5.0)
    );
    let count = app
        .world_mut()
        .query_filtered::<(), (With<PlayingCharacter>, Without<RemovePhysicsBody>)>()
        .iter(app.world())
        .count();
    assert_eq!(count, 1, "no second body");
}

#[test]
fn a_test_sets_a_shorter_linger_for_the_lingers_that_start_after() {
    let mut app = crawler_app();
    let bob = bob_in_the_dungeon(&mut app);
    run(&mut app, "spawn.set_linger_seconds 0.5").unwrap();
    assert!(run(&mut app, "spawn.set_linger_seconds -1").is_err());
    assert!(run(&mut app, "spawn.set_linger_seconds nan").is_err());
    leave(&mut app, 3);
    // Half a second at 64 ticks a second, not the two the dungeon set up.
    for _ in 0..40 {
        tick(&mut app);
    }
    assert!(
        app.world().get::<RemovePhysicsBody>(bob).is_some(),
        "gone after 0.5 s"
    );
}

#[test]
fn surviving_the_linger_is_a_safe_extraction_to_the_city() {
    let mut app = crawler_app();
    let bob = bob_in_the_dungeon(&mut app);
    leave(&mut app, 3);
    for _ in 0..140 {
        tick(&mut app);
    }
    assert!(
        app.world().get::<RemovePhysicsBody>(bob).is_some(),
        "gone after 2 s"
    );
    // Saved at a city spawn point (the home area's), so the next login is in the city.
    let feet = saved(&app).unwrap()["feet"].clone();
    assert_eq!(feet[0], json!(0.0));
    assert!(feet[2] == json!(20.0) || feet[2] == json!(-20.0), "{feet}");
}

#[test]
fn a_body_sent_to_the_city_while_lingering_leaves_at_once() {
    let mut app = crawler_app();
    let bob = bob_in_the_dungeon(&mut app);
    leave(&mut app, 3);
    // Killed: death return put it in the city.
    app.world_mut().entity_mut(bob).insert((
        Transform::from_translation(Vec3::new(0.0, 0.9, 20.0)),
        InArea(AreaId("city".to_string())),
    ));
    tick(&mut app);
    assert!(app.world().get::<RemovePhysicsBody>(bob).is_some());
    assert_eq!(saved(&app).unwrap()["feet"], json!([0.0, 0.0, 20.0]));
}

#[test]
fn in_the_city_a_body_leaves_at_once_and_logging_out_in_a_dungeon_lingers_too() {
    let mut app = crawler_app();
    with_dungeon(&mut app);
    enter(&mut app, 3);
    let bob = body(&mut app);
    leave(&mut app, 3);
    assert!(app.world().get::<RemovePhysicsBody>(bob).is_some());
    assert!(app.world().get::<Lingering>(bob).is_none());

    let mut app = crawler_app();
    let bob = bob_in_the_dungeon(&mut app);
    app.world_mut().write_message(CharacterLeft {
        player: PlayerId(3),
        character: super::bob().id,
    });
    tick(&mut app);
    assert!(
        app.world().get::<Lingering>(bob).is_some(),
        "no escape by logging out"
    );
}

#[test]
fn without_linger_time_a_body_leaves_at_once_everywhere() {
    let mut app = crawler_app();
    let bob = bob_in_the_dungeon(&mut app);
    app.world_mut()
        .resource_mut::<PlayerSpawnConfig>()
        .linger_seconds = 0.0;
    leave(&mut app, 3);
    assert!(app.world().get::<RemovePhysicsBody>(bob).is_some());
}
