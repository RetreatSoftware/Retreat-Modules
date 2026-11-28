//! Entry portals with only Bevy and the contract crates: the maximum entry level, a random arrival
//! point of the dungeon, the announced entrance portal and the protection that attacking ends.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, CommandResult, NetZoneWide, PhysicsTeleport, RemoveNetEntity, RetiredEntity,
    SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_entry_portals::*;

fn area(id: &str, safe: bool, min: Vec2, max: Vec2, max_level: Option<u32>) -> Area {
    Area {
        id: AreaId(id.to_string()),
        name: if safe { "City" } else { "Dungeon" }.to_string(),
        rules: AreaRules {
            safe,
            pvp: !safe,
            tier: u32::from(!safe),
            max_entry_level: max_level,
        },
        min,
        max,
        home: safe,
    }
}

const DUNGEON_POINTS: [Vec3; 3] = [
    Vec3::new(510.0, 0.0, 0.0),
    Vec3::new(520.0, 0.0, 5.0),
    Vec3::new(530.0, 0.0, -5.0),
];

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(4))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .add_plugins(EntryPortalsModulePlugin);
    let world = app.world_mut();
    world.insert_resource(MapAreas(vec![
        area("city", true, Vec2::splat(-40.0), Vec2::splat(40.0), None),
        area(
            "dungeon",
            false,
            Vec2::new(500.0, -20.0),
            Vec2::new(540.0, 20.0),
            Some(9),
        ),
    ]));
    let mut points = vec![SpawnPoint {
        feet: Vec3::new(0.0, 0.0, 8.0),
        yaw: 0.0,
    }];
    points.extend(DUNGEON_POINTS.map(|feet| SpawnPoint { feet, yaw: 1.0 }));
    world.insert_resource(SpawnPoints(points));
    world.insert_resource(EntryPortalSpots(vec![EntryPortalSpot {
        name: "gate".to_string(),
        position: Vec3::new(0.0, 0.0, -25.0),
        radius: 2.0,
        dungeon: AreaId("dungeon".to_string()),
    }]));
    world.insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

/// Ada (player 0, level `level`) standing at `feet`.
fn ada(app: &mut App, feet: Vec3, level: u32) -> Entity {
    app.world_mut()
        .spawn((
            Name::new("ada"),
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
            Transform::from_translation(feet + Vec3::Y * 0.9),
            CharacterLevel(level),
            LookAngles::default(),
            InArea(AreaId("city".to_string())),
        ))
        .id()
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn run(app: &mut App, line: &str) -> CommandResult {
    run_command_line(app.world_mut(), line)
}

fn ok(app: &mut App, line: &str) {
    run(app, line).unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

fn entrances(app: &mut App) -> Vec<(Vec3, Announcement)> {
    let world = app.world_mut();
    world
        .query_filtered::<(&MapMarker, &Transform, &Announcement, Has<NetZoneWide>), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .filter(|(marker, ..)| marker.kind == MarkerKind::EntrancePortal)
        .map(|(_, transform, announcement, zone_wide)| {
            assert!(zone_wide, "the whole dungeon is told");
            (transform.translation, announcement.clone())
        })
        .collect()
}

#[test]
fn entering_puts_the_character_at_a_random_arrival_point_announced_to_the_dungeon() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.5, 0.0, -25.0), 3);
    ok(&mut app, "portal.enter");
    let world = app.world();
    let teleport = world.get::<PhysicsTeleport>(body).expect("sent").0;
    let feet = teleport - Vec3::Y * 0.9;
    assert!(
        DUNGEON_POINTS
            .iter()
            .any(|point| point.distance(feet) < 1.0e-3),
        "a dungeon arrival point, got {feet}"
    );
    assert_eq!(world.get::<InArea>(body).unwrap().0.0, "dungeon");
    assert!(world.get::<Protection>(body).is_some(), "protected");
    let portals = entrances(&mut app);
    assert_eq!(portals.len(), 1);
    assert!(
        portals[0].0.distance(feet) < 1.0e-3,
        "the portal is at the arrival"
    );
    assert_eq!(portals[0].1.text, "Someone arrived: a portal opened");
    assert!(
        retreat_engine_api::ui_text_width(&portals[0].1.text, 18.0)
            <= retreat_engine_api::HUD_TEXT_WIDTH,
        "fits the HUD's text box"
    );
    ok(&mut app, "assert.entrance_portals 1");
}

#[test]
fn arrivals_are_random_among_the_dungeon_points() {
    let mut seen = Vec::new();
    for seed in 0..12 {
        let mut app = app();
        app.insert_resource(SimulationRng::from_seed(seed));
        let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
        ok(&mut app, "portal.enter");
        let at = app.world().get::<PhysicsTeleport>(body).unwrap().0;
        if !seen.iter().any(|known: &Vec3| known.distance(at) < 1.0e-3) {
            seen.push(at);
        }
    }
    assert!(
        seen.len() >= 2,
        "more than one arrival point is used: {seen:?}"
    );
}

#[test]
fn a_character_above_the_maximum_entry_level_is_refused_and_underleveled_entry_is_free() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 10);
    ok(&mut app, "portal.enter");
    assert!(
        app.world().get::<PhysicsTeleport>(body).is_none(),
        "not sent"
    );
    ok(
        &mut app,
        "assert.portal_notice Level 10 is too high (at most 9)",
    );
    assert!(entrances(&mut app).is_empty(), "nothing announced");
    app.world_mut().entity_mut(body).insert(CharacterLevel(1));
    ok(&mut app, "portal.enter");
    assert!(app.world().get::<PhysicsTeleport>(body).is_some());
    ok(&mut app, "assert.portal_notice");
    assert!(may_enter(9, Some(9)));
    assert!(!may_enter(10, Some(9)));
    assert!(may_enter(60, None));
}

#[test]
fn away_from_a_portal_nothing_happens_but_a_notice() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, 0.0), 1);
    ok(&mut app, "portal.enter");
    assert!(app.world().get::<PhysicsTeleport>(body).is_none());
    ok(&mut app, "assert.portal_notice Stand in a portal to enter");
}

#[test]
fn protection_lasts_its_time_and_ends_at_once_on_an_attack() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    ok(&mut app, "portal.enter");
    ok(&mut app, "assert.protected ada");
    // 4 s at 64 ticks a second.
    for _ in 0..255 {
        tick(&mut app);
    }
    ok(&mut app, "assert.protected ada");
    tick(&mut app);
    ok(&mut app, "assert.unprotected ada");
    // Again, and this time the character attacks.
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(0.0, 0.9, -25.0));
    ok(&mut app, "portal.enter");
    tick(&mut app);
    ok(&mut app, "assert.protected ada");
    app.world_mut()
        .write_message(AttackStarted { attacker: body });
    tick(&mut app);
    ok(&mut app, "assert.unprotected ada");
}

#[test]
fn an_entrance_portal_is_gone_after_its_time() {
    let mut app = app();
    app.insert_resource(EntryPortalsConfig {
        entrance_seconds: 1.0,
        ..EntryPortalsConfig::default()
    });
    ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    ok(&mut app, "portal.enter");
    for _ in 0..70 {
        tick(&mut app);
    }
    ok(&mut app, "assert.entrance_portals 0");
}
