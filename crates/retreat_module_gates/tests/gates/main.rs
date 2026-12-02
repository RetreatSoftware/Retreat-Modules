//! Gates with only Bevy and the contract crates: the first gate, spawning into free slots at free
//! spots, the shown rank, clearing by a boss, closing (everyone inside to the city, the dungeon
//! reset) and the rank text near a gate.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetPose, PhysicsTeleport, RemoveNetEntity, RetiredEntity, SimulationRng,
    UiHud, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_gates::*;

const TICKS_PER_SECOND: u32 = 64;

fn area(id: &str, x: f32, safe: bool, tier: u32) -> Area {
    Area {
        id: AreaId(id.to_string()),
        name: id.to_string(),
        rules: AreaRules {
            safe,
            pvp: !safe,
            tier,
            max_entry_level: None,
        },
        min: Vec2::new(x - 40.0, -40.0),
        max: Vec2::new(x + 40.0, 40.0),
        home: safe,
    }
}

fn config() -> GatesConfig {
    GatesConfig {
        slots: vec![
            GateSlot {
                dungeon: AreaId("dungeon_e".to_string()),
                rank: GateRank::E,
            },
            GateSlot {
                dungeon: AreaId("dungeon_d".to_string()),
                rank: GateRank::D,
            },
        ],
        spots: ["north", "south", "east"]
            .iter()
            .enumerate()
            .map(|(index, name)| GateSpot {
                name: name.to_string(),
                feet: Vec3::new(10.0 * index as f32, 0.0, -20.0),
            })
            .collect(),
        spawn_every_seconds: 1.0,
        first_gate: Some(("dungeon_e".to_string(), "north".to_string())),
        lifetime_seconds: 10.0,
        close_after_clear_seconds: 2.0,
        misjudge_one_in: 0,
        ..GatesConfig::default()
    }
}

#[derive(Resource, Default)]
struct Resets(Vec<DungeonReset>);

fn collect_resets(mut resets: MessageReader<DungeonReset>, mut seen: ResMut<Resets>) {
    seen.0.extend(resets.read().cloned());
}

fn app(config: GatesConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(7))
        .insert_resource(Time::<Fixed>::from_hz(f64::from(TICKS_PER_SECOND)))
        .insert_resource(config)
        .add_plugins(GatesModulePlugin)
        .init_resource::<Resets>()
        .add_systems(FixedUpdate, collect_resets.after(GameplaySystems::Act));
    let world = app.world_mut();
    world.insert_resource(MapAreas(vec![
        area("city", 0.0, true, 0),
        area("dungeon_e", 500.0, false, 1),
        area("dungeon_d", 700.0, false, 2),
    ]));
    world.insert_resource(SpawnPoints(vec![SpawnPoint {
        feet: Vec3::new(0.0, 0.0, 8.0),
        yaw: 0.0,
    }]));
    app
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn ticks(app: &mut App, count: u32) {
    for _ in 0..count {
        tick(app);
    }
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

fn fails(app: &mut App, line: &str) -> String {
    match run_command_line(app.world_mut(), line) {
        Ok(_) => panic!("`{line}` should fail"),
        Err(error) => error.to_string(),
    }
}

/// The open gates: dungeon, shown rank, cleared, where it stands, the true rank.
fn gates(app: &mut App) -> Vec<(String, GateRank, bool, Vec3, GateRank)> {
    let world = app.world_mut();
    let mut found: Vec<_> = world
        .query_filtered::<(&EntryGate, &NetPose, &GateLife), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .map(|(gate, pose, life)| {
            (
                gate.dungeon.0.clone(),
                gate.shown_rank,
                gate.cleared,
                pose.translation,
                life.true_rank,
            )
        })
        .collect();
    found.sort_by(|a, b| a.0.cmp(&b.0));
    found
}

fn character(app: &mut App, id: u32, feet: Vec3, area: &str) -> Entity {
    app.world_mut()
        .spawn((
            Name::new(format!("body_{id}")),
            PlayerId(id),
            Transform::from_translation(feet + Vec3::Y * 0.9),
            InArea(AreaId(area.to_string())),
            LookAngles::default(),
        ))
        .id()
}

#[test]
fn the_first_gate_opens_when_the_map_is_there_at_its_spot_with_its_true_rank() {
    let mut app = app(config());
    let areas = std::mem::take(&mut *app.world_mut().resource_mut::<MapAreas>());
    tick(&mut app);
    ok(&mut app, "assert.gates 0");
    app.world_mut().insert_resource(areas);
    tick(&mut app);
    ok(&mut app, "assert.gates 1");
    ok(&mut app, "assert.gate dungeon_e open");
    ok(&mut app, "assert.gate dungeon_d closed");
    assert_eq!(
        gates(&mut app),
        vec![(
            "dungeon_e".to_string(),
            GateRank::E,
            false,
            Vec3::new(0.0, 0.0, -20.0),
            GateRank::E
        )]
    );
    let gate = retreat_gameplay_api::named_entity(app.world_mut(), "gate_1");
    assert!(gate.is_some(), "named gate_1");
}

#[test]
fn a_gate_appears_every_period_into_a_free_slot_at_a_free_spot_until_all_slots_are_used() {
    let mut app = app(config());
    tick(&mut app);
    ticks(&mut app, TICKS_PER_SECOND);
    let open = gates(&mut app);
    assert_eq!(open.len(), 2, "{open:?}");
    assert_eq!(open[0].0, "dungeon_d");
    assert_eq!(
        open[0].1,
        GateRank::D,
        "never misjudged with misjudge_one_in 0"
    );
    assert_ne!(open[0].3, open[1].3, "two spots");
    // Every slot is used: no third gate however long.
    ticks(&mut app, 3 * TICKS_PER_SECOND);
    assert_eq!(gates(&mut app).len(), 2);
    assert!(fails(&mut app, "gates.open dungeon_d east").contains("already open"));
}

#[test]
fn a_misjudged_gate_shows_one_rank_below_its_true_rank() {
    let mut app = app(GatesConfig {
        misjudge_one_in: 1,
        first_gate: None,
        ..config()
    });
    tick(&mut app);
    ok(&mut app, "gates.open dungeon_d south C");
    ok(&mut app, "gates.close dungeon_d");
    tick(&mut app);
    ok(&mut app, "assert.gates 0");
    ok(&mut app, "gates.spawn_now");
    ok(&mut app, "gates.spawn_now");
    let open = gates(&mut app);
    let d = open.iter().find(|gate| gate.0 == "dungeon_d").unwrap();
    assert_eq!((d.1, d.4), (GateRank::E, GateRank::D));
    let e = open.iter().find(|gate| gate.0 == "dungeon_e").unwrap();
    assert_eq!(
        (e.1, e.4),
        (GateRank::E, GateRank::E),
        "an E gate is always right"
    );
}

#[test]
fn at_the_end_of_its_life_everyone_inside_goes_to_the_city_and_the_dungeon_is_reset() {
    let mut app = app(GatesConfig {
        spawn_every_seconds: 1000.0,
        ..config()
    });
    tick(&mut app);
    let inside = character(&mut app, 0, Vec3::new(500.0, 0.0, 0.0), "dungeon_e");
    let other = character(&mut app, 1, Vec3::new(700.0, 0.0, 0.0), "dungeon_d");
    ticks(&mut app, 10 * TICKS_PER_SECOND - 2);
    ok(&mut app, "assert.gate dungeon_e open");
    assert!(app.world().resource::<Resets>().0.is_empty());
    tick(&mut app);
    ok(&mut app, "assert.gate dungeon_e closed");
    assert_eq!(
        app.world().get::<PhysicsTeleport>(inside).map(|t| t.0),
        Some(Vec3::new(0.0, 0.9, 8.0)),
        "sent to the city's arrival point"
    );
    assert_eq!(
        app.world().get::<InArea>(inside).map(|a| a.0.0.as_str()),
        Some("city")
    );
    assert!(app.world().get::<PhysicsTeleport>(other).is_none());
    assert_eq!(
        app.world().resource::<Resets>().0,
        vec![DungeonReset {
            area: AreaId("dungeon_e".to_string()),
        }]
    );
}

#[test]
fn a_defeated_boss_clears_its_gate_which_closes_soon_after_and_tells_the_dungeon() {
    let mut app = app(GatesConfig {
        spawn_every_seconds: 1000.0,
        ..config()
    });
    tick(&mut app);
    app.world_mut().write_message(BossDefeated {
        area: AreaId("dungeon_e".to_string()),
        feet: Vec3::new(520.0, 0.0, 5.0),
    });
    tick(&mut app);
    ok(&mut app, "assert.gate dungeon_e cleared");
    let texts: Vec<String> = {
        let world = app.world_mut();
        world
            .query::<&Announcement>()
            .iter(world)
            .map(|announcement| announcement.text.clone())
            .collect()
    };
    assert_eq!(texts, vec!["Boss down: gate closes in 1 min".to_string()]);
    assert!(
        retreat_engine_api::ui_text_width(&texts[0], 18.0) <= retreat_engine_api::HUD_TEXT_WIDTH
    );
    // 2 s after the clear (not its 10 s life) it closes.
    ticks(&mut app, 2 * TICKS_PER_SECOND - 1);
    ok(&mut app, "assert.gate dungeon_e cleared");
    tick(&mut app);
    ok(&mut app, "assert.gate dungeon_e closed");
}

#[test]
fn this_machines_character_reads_the_rank_near_a_gate_and_nothing_far_away() {
    let mut app = app(config());
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    tick(&mut app);
    ok(&mut app, "gates.open dungeon_d south");
    let body = character(&mut app, 0, Vec3::new(0.0, 0.0, -14.0), "city");
    app.world_mut().entity_mut(body).insert(PlayingCharacter {
        id: CharacterId("ada-1".to_string()),
        name: "Ada".to_string(),
        account: AccountId("ada".to_string()),
    });
    app.update();
    ok(&mut app, "assert.gate_rank_text Rank E gate");
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(12.0, 0.9, -19.0));
    app.update();
    ok(&mut app, "assert.gate_rank_text Rank D gate");
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(0.0, 0.9, 30.0));
    app.update();
    ok(&mut app, "assert.gate_rank_text none");
    assert!(
        !app.world()
            .resource::<UiHud>()
            .widget("gate_rank_text")
            .unwrap()
            .visible
    );
}

#[test]
fn commands_name_what_is_wrong() {
    let mut app = app(config());
    tick(&mut app);
    assert!(fails(&mut app, "gates.open nowhere north").contains("no gate slot `nowhere`"));
    assert!(fails(&mut app, "gates.open dungeon_d moon").contains("no gate spot `moon`"));
    assert!(fails(&mut app, "gates.open dungeon_d south Z").contains("not a rank"));
    assert!(fails(&mut app, "gates.open dungeon_d north").contains("already stands at spot"));
    assert!(fails(&mut app, "gates.close dungeon_d").contains("no gate into `dungeon_d`"));
    assert!(fails(&mut app, "assert.gate dungeon_e gone").contains("not a gate state"));
}

#[test]
fn every_slot_without_an_open_gate_is_published_as_closed() {
    let names = |app: &App| -> Vec<String> {
        app.world()
            .resource::<ClosedDungeons>()
            .0
            .iter()
            .map(|area| area.0.clone())
            .collect()
    };
    let mut app = app(GatesConfig {
        spawn_every_seconds: 1000.0,
        ..config()
    });
    assert_eq!(
        names(&app),
        ["dungeon_d", "dungeon_e"],
        "closed before any tick"
    );
    tick(&mut app);
    assert_eq!(
        names(&app),
        ["dungeon_d"],
        "the first gate opened dungeon_e"
    );
    ok(&mut app, "gates.close dungeon_e");
    tick(&mut app);
    assert_eq!(names(&app), ["dungeon_d", "dungeon_e"]);
}
