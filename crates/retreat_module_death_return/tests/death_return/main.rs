//! Death return with only Bevy and the contract crates: a dead player is sent to the city at once and
//! its revival is asked for; monsters and bodies without a saved character are left alone.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, PhysicsTeleport, SimulationRng};
use retreat_gameplay_api::*;
use retreat_module_death_return::*;

#[derive(Resource, Default)]
struct Revived(Vec<Entity>);

fn collect(mut requests: MessageReader<ReviveRequested>, mut seen: ResMut<Revived>) {
    seen.0.extend(requests.read().map(|request| request.target));
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .init_resource::<Revived>()
        .add_plugins(DeathReturnModulePlugin)
        .add_systems(FixedUpdate, collect.after(GameplaySystems::Respawned));
    let world = app.world_mut();
    world.insert_resource(MapAreas(vec![
        Area {
            id: AreaId("city".to_string()),
            name: "City".to_string(),
            rules: AreaRules {
                safe: true,
                pvp: false,
                tier: 0,
                max_entry_level: None,
            },
            min: Vec2::splat(-40.0),
            max: Vec2::splat(40.0),
            home: true,
        },
        Area {
            id: AreaId("dungeon".to_string()),
            name: "Dungeon".to_string(),
            rules: AreaRules {
                safe: false,
                pvp: true,
                tier: 1,
                max_entry_level: None,
            },
            min: Vec2::new(460.0, -40.0),
            max: Vec2::new(540.0, 40.0),
            home: false,
        },
    ]));
    world.insert_resource(SpawnPoints(vec![
        SpawnPoint {
            feet: Vec3::new(0.0, 0.0, 8.0),
            yaw: 0.25,
        },
        SpawnPoint {
            feet: Vec3::new(500.0, 0.0, 0.0),
            yaw: 0.0,
        },
    ]));
    app
}

fn die(app: &mut App, victim: Entity, faction: CombatFaction) {
    app.world_mut().write_message(CombatantDied {
        victim,
        faction,
        killer: None,
        position: Vec3::new(500.0, 0.9, 0.0),
    });
    app.world_mut().run_schedule(FixedUpdate);
}

#[test]
fn the_dead_go_back_to_the_city_at_once_and_are_revived() {
    let mut app = app();
    let ada = app
        .world_mut()
        .spawn((
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
            Transform::from_xyz(500.0, 0.9, 0.0),
            InArea(AreaId("dungeon".to_string())),
            LookAngles::default(),
        ))
        .id();
    die(&mut app, ada, CombatFaction::Player);
    let world = app.world();
    let to = world.get::<PhysicsTeleport>(ada).expect("sent home").0;
    assert_eq!(
        to - Vec3::Y * 0.9,
        Vec3::new(0.0, 0.0, 8.0),
        "the city's point"
    );
    assert_eq!(world.get::<InArea>(ada).unwrap().0.0, "city");
    assert_eq!(world.get::<LookAngles>(ada).unwrap().yaw, 0.25);
    assert_eq!(world.resource::<Revived>().0, vec![ada]);
}

#[test]
fn monsters_and_unsaved_bodies_stay_where_they_are() {
    let mut app = app();
    let rat = app
        .world_mut()
        .spawn(Transform::from_xyz(500.0, 0.9, 0.0))
        .id();
    die(&mut app, rat, CombatFaction::Monster);
    let dummy = app
        .world_mut()
        .spawn((PlayerId(1), Transform::from_xyz(500.0, 0.9, 0.0)))
        .id();
    die(&mut app, dummy, CombatFaction::Player);
    let world = app.world();
    assert!(world.get::<PhysicsTeleport>(rat).is_none());
    assert!(world.get::<PhysicsTeleport>(dummy).is_none());
    assert!(world.resource::<Revived>().0.is_empty());
}
