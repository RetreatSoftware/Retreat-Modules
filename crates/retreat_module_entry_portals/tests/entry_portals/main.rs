//! Entry portals with only Bevy and the contract crates: the maximum entry level, the dungeon's fixed
//! entrance where everyone arrives, the announced arrival, the short way out and the protection that
//! attacking ends.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, CommandResult, NetPose, NetZoneWide, PhysicsTeleport, RemoveNetEntity,
    RetiredEntity, SimulationRng, run_command_line,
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

/// The dungeon's fixed entrance.
const ENTRANCE: Vec3 = Vec3::new(505.0, 0.0, 0.0);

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
    world.insert_resource(DungeonEntrances(vec![DungeonEntrance {
        name: "gate".to_string(),
        feet: ENTRANCE,
        yaw: 1.0,
        radius: 1.5,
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

/// Ticks of a 2 s channel at 64 ticks a second.
const CHANNEL_TICKS: usize = 128;

/// Presses `line` and waits out the whole channel: the trip is done when this returns.
fn channeled(app: &mut App, line: &str) {
    ok(app, line);
    for _ in 0..CHANNEL_TICKS {
        tick(app);
    }
}

fn enter(app: &mut App) {
    channeled(app, "portal.enter");
}

fn leave(app: &mut App) {
    channeled(app, "portal.leave");
}

/// The arrival announcements this machine has: place and text (each sent to the whole dungeon).
fn announcements(app: &mut App) -> Vec<(Vec3, String)> {
    let world = app.world_mut();
    world
        .query_filtered::<(&Transform, &Announcement, Has<NetZoneWide>), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .map(|(transform, announcement, zone_wide)| {
            assert!(zone_wide, "the whole dungeon is told");
            (transform.translation, announcement.text.clone())
        })
        .collect()
}

/// Ada stands where she arrived (the physics step would put her there).
fn stand_at_arrival(app: &mut App, body: Entity) {
    let to = app.world().get::<PhysicsTeleport>(body).expect("sent").0;
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_translation(to))
        .remove::<PhysicsTeleport>();
}

#[test]
fn everyone_arrives_at_the_dungeons_fixed_entrance_and_the_dungeon_is_told() {
    let mut app = app();
    tick(&mut app);
    ok(&mut app, "assert.entrance_portals 1");
    let body = ada(&mut app, Vec3::new(0.5, 0.0, -25.0), 3);
    enter(&mut app);
    let world = app.world();
    let feet = world.get::<PhysicsTeleport>(body).expect("sent").0 - Vec3::Y * 0.9;
    assert!(
        feet.distance(ENTRANCE) < 1.0e-3,
        "at the entrance, got {feet}"
    );
    assert_eq!(world.get::<InArea>(body).unwrap().0.0, "dungeon");
    assert_eq!(world.get::<LookAngles>(body).unwrap().yaw, 1.0);
    assert!(world.get::<Protection>(body).is_some(), "protected");
    ok(&mut app, "assert.way_out ada yes");
    let told = announcements(&mut app);
    assert_eq!(told.len(), 1);
    assert!(told[0].0.distance(ENTRANCE) < 1.0e-3, "told where");
    assert_eq!(told[0].1, ARRIVAL_TEXT);
    assert!(
        retreat_engine_api::ui_text_width(ARRIVAL_TEXT, 18.0) <= retreat_engine_api::HUD_TEXT_WIDTH,
        "fits the HUD's text box"
    );
    // A second arrival: the same entrance, a second announcement; still one entrance portal.
    stand_at_arrival(&mut app, body);
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(0.0, 0.9, -25.0));
    enter(&mut app);
    let again = app.world().get::<PhysicsTeleport>(body).unwrap().0 - Vec3::Y * 0.9;
    assert!(again.distance(ENTRANCE) < 1.0e-3);
    assert_eq!(announcements(&mut app).len(), 2);
    tick(&mut app);
    ok(&mut app, "assert.entrance_portals 1");
    assert!(
        DUNGEON_POINTS
            .iter()
            .all(|point| point.distance(ENTRANCE) > 1.0),
        "the area's spawn points are not used for arrivals"
    );
}

#[test]
fn the_entrance_lets_the_arrival_out_only_right_after_arriving() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    enter(&mut app);
    stand_at_arrival(&mut app, body);
    leave(&mut app);
    let home = app
        .world()
        .get::<PhysicsTeleport>(body)
        .expect("sent home")
        .0;
    assert_eq!(
        home - Vec3::Y * 0.9,
        Vec3::new(0.0, 0.0, 8.0),
        "the city's point"
    );
    assert_eq!(app.world().get::<InArea>(body).unwrap().0.0, "city");
    ok(&mut app, "assert.way_out ada no");
    // Again, and wait past the 5 s: the way out is closed.
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(0.0, 0.9, -25.0))
        .remove::<PhysicsTeleport>();
    enter(&mut app);
    stand_at_arrival(&mut app, body);
    for _ in 0..319 {
        tick(&mut app);
    }
    ok(&mut app, "assert.way_out ada yes");
    tick(&mut app);
    ok(&mut app, "assert.way_out ada no");
    ok(&mut app, "portal.leave");
    assert!(
        app.world().get::<PhysicsTeleport>(body).is_none(),
        "not sent"
    );
    ok(&mut app, "assert.portal_notice The way out is closed");
    // In time but away from the entrance: nothing either.
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(0.0, 0.9, -25.0));
    enter(&mut app);
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(515.0, 0.9, 0.0))
        .remove::<PhysicsTeleport>();
    ok(&mut app, "portal.leave");
    assert!(app.world().get::<PhysicsTeleport>(body).is_none());
    ok(
        &mut app,
        "assert.portal_notice Stand in the entrance to leave",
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
    assert!(announcements(&mut app).is_empty(), "nothing announced");
    app.world_mut().entity_mut(body).insert(CharacterLevel(1));
    enter(&mut app);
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
    enter(&mut app);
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
    enter(&mut app);
    tick(&mut app);
    ok(&mut app, "assert.protected ada");
    app.world_mut()
        .write_message(AttackStarted { attacker: body });
    tick(&mut app);
    ok(&mut app, "assert.unprotected ada");
}

#[test]
fn an_arrival_announcement_is_gone_after_its_time() {
    let mut app = app();
    app.insert_resource(EntryPortalsConfig {
        announcement_seconds: 1.0,
        ..EntryPortalsConfig::default()
    });
    ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    enter(&mut app);
    assert_eq!(announcements(&mut app).len(), 1);
    for _ in 0..70 {
        tick(&mut app);
    }
    assert!(announcements(&mut app).is_empty());
    ok(&mut app, "assert.entrance_portals 1");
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

#[test]
fn entering_and_leaving_are_heard_once_each_where_the_character_arrives() {
    let mut app = app();
    app.insert_resource(EntryPortalsConfig {
        portal_sound: Some(SoundCue::new("sounds/portal.wav", 0.5)),
        ..EntryPortalsConfig::default()
    });
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    tick(&mut app);
    tick(&mut app);
    assert!(heard(&mut app).is_empty());
    enter(&mut app);
    tick(&mut app);
    assert_eq!(
        heard(&mut app),
        [("portal/ada/1".to_string(), Some(ENTRANCE))]
    );
    stand_at_arrival(&mut app, body);
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a trip is heard once");
    leave(&mut app);
    tick(&mut app);
    assert_eq!(
        heard(&mut app),
        [("portal/ada/2".to_string(), Some(Vec3::new(0.0, 0.0, 8.0)))]
    );
}

#[test]
fn trips_are_silent_by_default() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    tick(&mut app);
    enter(&mut app);
    tick(&mut app);
    assert_eq!(app.world().get::<PortalTrips>(body).unwrap().trips, 1);
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid EntryPortalsConfig: portal_sound")]
fn a_too_loud_portal_names_its_field() {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(EntryPortalsConfig {
            portal_sound: Some(SoundCue::new("sounds/portal.wav", 99.0)),
            ..EntryPortalsConfig::default()
        })
        .add_plugins(EntryPortalsModulePlugin);
}

/// A cancel notice and what makes it happen.
type Interruption = (&'static str, fn(&mut App, Entity));

fn channel_of(app: &App, body: Entity) -> Option<Channel> {
    app.world().get::<Channel>(body).copied()
}

fn channel_notice(app: &App, body: Entity) -> String {
    app.world()
        .get::<ChannelNotice>(body)
        .map_or(String::new(), |notice| notice.text.clone())
}

#[test]
fn the_trip_happens_only_when_the_channel_completes() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    ok(&mut app, "portal.enter");
    let started = channel_of(&app, body).expect("a channel started");
    assert_eq!(started.action, ChannelAction::EnterDungeon);
    assert_eq!(started.total_ticks, CHANNEL_TICKS as u32);
    assert!(
        app.world().get::<PhysicsTeleport>(body).is_none(),
        "not yet"
    );
    for _ in 0..CHANNEL_TICKS - 1 {
        tick(&mut app);
    }
    let almost = channel_of(&app, body).expect("still channeling");
    assert!(almost.fraction() > 0.99 && almost.fraction() < 1.0);
    assert!(
        app.world().get::<PhysicsTeleport>(body).is_none(),
        "not yet"
    );
    tick(&mut app);
    assert!(channel_of(&app, body).is_none(), "the channel ended");
    assert!(app.world().get::<PhysicsTeleport>(body).is_some(), "sent");
}

#[test]
fn moving_a_hit_an_attack_or_death_cancel_the_channel_with_no_trip() {
    let cases: [Interruption; 4] = [
        ("Cancelled: you moved", |app, body| {
            app.world_mut()
                .entity_mut(body)
                .insert(Transform::from_xyz(2.0, 0.9, -25.0));
        }),
        ("Cancelled: you were hit", |app, body| {
            app.world_mut().write_message(HitApplied {
                target: body,
                attacker: None,
                amount: 5,
                kind: HitKind::Melee,
                blocked: false,
                remaining: 20,
            });
        }),
        ("Cancelled: you attacked", |app, body| {
            app.world_mut()
                .write_message(AttackStarted { attacker: body });
        }),
        ("Cancelled", |app, body| {
            let mut health = Health::full(10);
            health.apply_damage(10);
            app.world_mut().entity_mut(body).insert(health);
        }),
    ];
    for (text, interrupt) in cases {
        let mut app = app();
        let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
        ok(&mut app, "portal.enter");
        for _ in 0..40 {
            tick(&mut app);
        }
        assert!(channel_of(&app, body).is_some(), "{text}: still going");
        interrupt(&mut app, body);
        tick(&mut app);
        assert!(channel_of(&app, body).is_none(), "{text}: cancelled");
        assert_eq!(channel_notice(&app, body), text);
        for _ in 0..CHANNEL_TICKS {
            tick(&mut app);
        }
        assert!(
            app.world().get::<PhysicsTeleport>(body).is_none(),
            "{text}: no trip"
        );
    }
}

#[test]
fn a_blocked_hit_does_not_cancel_and_pressing_again_does() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    ok(&mut app, "portal.enter");
    app.world_mut().write_message(HitApplied {
        target: body,
        attacker: None,
        amount: 0,
        kind: HitKind::Melee,
        blocked: true,
        remaining: 20,
    });
    tick(&mut app);
    assert!(
        channel_of(&app, body).is_some(),
        "a blocked hit costs nothing"
    );
    ok(&mut app, "portal.interact");
    assert!(channel_of(&app, body).is_none(), "pressing again cancels");
    assert_eq!(channel_notice(&app, body), "Cancelled");
    for _ in 0..CHANNEL_TICKS {
        tick(&mut app);
    }
    assert!(app.world().get::<PhysicsTeleport>(body).is_none());
}

#[test]
fn the_interact_key_enters_in_a_city_portal_and_leaves_in_the_entrance() {
    let mut app = app();
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    channeled(&mut app, "portal.interact");
    let at = app.world().get::<PhysicsTeleport>(body).expect("entered").0;
    assert!((at - Vec3::Y * 0.9).distance(ENTRANCE) < 1.0e-3);
    stand_at_arrival(&mut app, body);
    ok(&mut app, "portal.interact");
    assert_eq!(
        channel_of(&app, body).map(|channel| channel.action),
        Some(ChannelAction::LeaveEntrance)
    );
    for _ in 0..CHANNEL_TICKS {
        tick(&mut app);
    }
    assert_eq!(app.world().get::<InArea>(body).unwrap().0.0, "city");
}

#[test]
fn a_leave_channel_started_in_time_completes_after_the_way_out_closed() {
    let mut app = app();
    app.insert_resource(EntryPortalsConfig {
        way_out_seconds: 1.0,
        ..EntryPortalsConfig::default()
    });
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    enter(&mut app);
    stand_at_arrival(&mut app, body);
    ok(&mut app, "portal.leave");
    assert!(channel_of(&app, body).is_some());
    for _ in 0..CHANNEL_TICKS {
        tick(&mut app);
    }
    ok(&mut app, "assert.way_out ada no");
    assert_eq!(app.world().get::<InArea>(body).unwrap().0.0, "city");
}

#[test]
fn zero_seconds_is_an_instant_trip() {
    let mut app = app();
    app.insert_resource(EntryPortalsConfig {
        enter_seconds: 0.0,
        ..EntryPortalsConfig::default()
    });
    let body = ada(&mut app, Vec3::new(0.0, 0.0, -25.0), 1);
    ok(&mut app, "portal.enter");
    assert!(channel_of(&app, body).is_none());
    assert!(app.world().get::<PhysicsTeleport>(body).is_some());
}

#[test]
fn an_open_gate_is_entered_like_a_city_portal_and_its_level_limit_applies() {
    let mut app = app();
    app.world_mut().insert_resource(EntryPortalSpots::default());
    tick(&mut app);
    let gate = app
        .world_mut()
        .spawn((
            Name::new("gate_1"),
            NetPose::at(Vec3::new(10.0, 0.0, 10.0)),
            EntryGate {
                dungeon: AreaId("dungeon".to_string()),
                shown_rank: GateRank::E,
                reach: 2.0,
                cleared: false,
            },
        ))
        .id();
    let high = ada(&mut app, Vec3::new(10.5, 0.0, 10.0), 12);
    ok(&mut app, "portal.enter");
    ok(
        &mut app,
        "assert.portal_notice Level 12 is too high (at most 9)",
    );
    app.world_mut().entity_mut(high).insert(CharacterLevel(3));
    enter(&mut app);
    let feet = app.world().get::<PhysicsTeleport>(high).expect("sent").0 - Vec3::Y * 0.9;
    assert!(
        feet.distance(ENTRANCE) < 1.0e-3,
        "at the entrance, got {feet}"
    );
    // A gate that closed is no way in.
    stand_at_arrival(&mut app, high);
    app.world_mut()
        .entity_mut(high)
        .insert(Transform::from_xyz(10.0, 0.9, 10.0))
        .insert(InArea(AreaId("city".to_string())));
    app.world_mut().entity_mut(gate).insert(RemoveNetEntity);
    ok(&mut app, "portal.enter");
    ok(&mut app, "assert.portal_notice Stand in a portal to enter");
}
