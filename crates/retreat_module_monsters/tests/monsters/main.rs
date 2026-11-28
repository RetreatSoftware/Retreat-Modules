//! Monsters with only Bevy and the contract crates: appearing at spots, noticing and winding up,
//! a swing that touches, experience and a drop on death, and coming back after the kind's time.
//! Bodies do not move here (no physics); the testbed's scripts show them walking.

use bevy::prelude::*;
use retreat_engine_api::{
    CastHit, CommandRegistry, LagCaster, NetServerDriven, PhysicsVelocitySet, RayCast,
    RetiredEntity, ShapeCast, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_monsters::*;

fn kind() -> MonsterKind {
    MonsterKind {
        id: "rat".to_string(),
        name: "Rat".to_string(),
        health: 20,
        speed: 3.0,
        notice_radius: 8.0,
        leash_radius: 15.0,
        attack: MonsterAttack {
            damage: 6,
            reach: 1.5,
            arc_degrees: 90.0,
            windup_seconds: 0.25,
            recover_seconds: 0.5,
        },
        respawn_seconds: 2.0,
        xp: 25,
        loot_table: Some("rat".to_string()),
        item_level: 2,
        color: [0.5, 0.4, 0.3],
        scale: 0.7,
    }
}

fn find(world: &mut World, name: &str) -> Option<Entity> {
    world
        .query_filtered::<(Entity, &Name), Without<RetiredEntity>>()
        .iter(world)
        .find(|(_, found)| found.as_str() == name)
        .map(|(entity, _)| entity)
}

/// Every ball of a swing meets the player `ada` (when it is there).
fn meets_ada(world: &mut World, _: &ShapeCast, _: f64) -> Option<CastHit> {
    let entity = find(world, "ada")?;
    Some(CastHit {
        entity,
        name: "ada".to_string(),
        distance: 0.5,
        point: Vec3::ZERO,
        normal: Vec3::Y,
    })
}

fn no_ray(_: &mut World, _: &RayCast, _: f64) -> Option<CastHit> {
    None
}

#[derive(Resource, Default)]
struct Seen {
    hits: Vec<(Entity, u32)>,
    xp: Vec<(Entity, u32)>,
}

fn collect(
    mut hits: MessageReader<HitRequested>,
    mut xp: MessageReader<XpAwarded>,
    mut seen: ResMut<Seen>,
) {
    seen.hits
        .extend(hits.read().map(|hit| (hit.target, hit.amount)));
    seen.xp
        .extend(xp.read().map(|award| (award.body, award.amount)));
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(3))
        .insert_resource(LagCaster {
            ray: no_ray,
            shape: meets_ada,
        })
        .insert_resource(GridItemCatalog {
            bases: vec![ItemBase {
                id: "gold".to_string(),
                name: "Gold".to_string(),
                size: UVec2::ONE,
                max_stack: 100,
                ..Default::default()
            }],
            rarities: vec![ItemRarity {
                id: "common".to_string(),
                name: "Common".to_string(),
                weight: 1,
                affixes: (0, 0),
                color: [1.0; 3],
            }],
            affixes: Vec::new(),
        })
        .insert_resource(LootTables {
            tables: vec![LootTable {
                id: "rat".to_string(),
                items: (0, 0),
                gold: (5, 5),
                bases: Vec::new(),
            }],
            gold_base: "gold".to_string(),
        })
        .insert_resource(MonstersConfig {
            kinds: vec![kind()],
            ..Default::default()
        })
        .init_resource::<Seen>()
        .add_plugins(MonstersModulePlugin)
        .add_systems(FixedUpdate, collect.after(GameplaySystems::Progress));
    app.world_mut()
        .insert_resource(MonsterSpots(vec![MonsterSpot {
            name: "den".to_string(),
            kind: "rat".to_string(),
            feet: Vec3::new(500.0, 0.0, 0.0),
            yaw: 0.0,
        }]));
    app.world_mut().insert_resource(MapAreas(vec![Area {
        id: AreaId("dungeon".to_string()),
        name: "Dungeon".to_string(),
        rules: AreaRules {
            safe: false,
            pvp: true,
            tier: 1,
            max_entry_level: None,
        },
        min: Vec2::new(450.0, -50.0),
        max: Vec2::new(550.0, 50.0),
        home: true,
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

fn player(app: &mut App, x: f32) -> Entity {
    app.world_mut()
        .spawn((
            Name::new("ada"),
            PlayerId(0),
            Transform::from_xyz(x, 0.9, 0.0),
            Health::full(100),
            CombatFaction::Player,
        ))
        .id()
}

#[test]
fn a_monster_appears_at_its_spot_server_driven_and_idle() {
    let mut app = app();
    tick(&mut app);
    ok(&mut app, "assert.monsters 1");
    ok(&mut app, "assert.monster_alive den");
    ok(&mut app, "assert.monster_mode den idle");
    let rat = find(app.world_mut(), "monster_den_1").expect("spawned");
    let world = app.world();
    assert!(world.get::<NetServerDriven>(rat).is_some());
    assert_eq!(world.get::<Health>(rat).unwrap().max(), 20);
    assert_eq!(
        world.get::<CombatFaction>(rat),
        Some(&CombatFaction::Monster)
    );
}

#[test]
fn it_chases_a_noticed_player_and_winds_up_and_swings_in_reach() {
    let mut app = app();
    tick(&mut app);
    let ada = player(&mut app, 505.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den chase");
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    let velocity = app.world().get::<PhysicsVelocitySet>(rat).unwrap().0;
    assert!(velocity.x > 2.9, "walks towards the player: {velocity}");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(501.0, 0.9, 0.0));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den windup");
    // A quarter of a second of wind-up, then the swing lands.
    ticks(&mut app, 16);
    ok(&mut app, "assert.monster_mode den recover");
    assert_eq!(app.world().resource::<Seen>().hits, [(ada, 6)]);
}

#[test]
fn a_far_player_is_not_noticed() {
    let mut app = app();
    tick(&mut app);
    player(&mut app, 520.0);
    ticks(&mut app, 5);
    ok(&mut app, "assert.monster_mode den idle");
}

#[test]
fn a_kill_gives_experience_and_a_drop_and_the_kind_comes_back() {
    let mut app = app();
    tick(&mut app);
    let ada = player(&mut app, 520.0);
    let bob = app
        .world_mut()
        .spawn((
            Name::new("bob"),
            PlayerId(1),
            Transform::from_xyz(521.0, 0.9, 0.0),
            Health::full(100),
            CombatFaction::Player,
        ))
        .id();
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    // Bob hurts it for 5 first; in the next tick Ada's 15 kill it (health judged the hits).
    let hit = |target, attacker, amount| HitApplied {
        target,
        attacker: Some(attacker),
        amount,
        kind: HitKind::Melee,
        blocked: false,
        remaining: 0,
    };
    app.world_mut().write_message(hit(rat, bob, 5));
    tick(&mut app);
    app.world_mut().write_message(hit(rat, ada, 15));
    app.world_mut().write_message(CombatantDied {
        victim: rat,
        faction: CombatFaction::Monster,
        killer: Some(ada),
        position: Vec3::new(500.0, 0.9, 0.0),
    });
    tick(&mut app);
    // 25 experience split by damage: 15 of 20 and 5 of 20, the rounding left to the top dealer.
    let mut xp = app.world().resource::<Seen>().xp.clone();
    xp.sort();
    let mut expected = vec![(ada, 19), (bob, 6)];
    expected.sort();
    assert_eq!(xp, expected);
    ok(&mut app, "assert.monster_dead den");
    let drop = find(app.world_mut(), "loot_drop_den_1").expect("a drop");
    assert_eq!(
        app.world().get::<LootPile>(drop).unwrap().items,
        1,
        "5 gold"
    );
    // Two seconds later it is back, as its second life.
    ticks(&mut app, 120);
    ok(&mut app, "assert.monster_dead den");
    ticks(&mut app, 10);
    ok(&mut app, "assert.monster_alive den");
    assert!(find(app.world_mut(), "monster_den_2").is_some());
    // An emptied drop goes.
    set_loot_pile_contents(app.world_mut(), drop, Vec::new());
    tick(&mut app);
    assert!(
        app.world()
            .get::<retreat_engine_api::RemoveNetEntity>(drop)
            .is_some()
    );
}

#[test]
fn respawn_now_skips_the_wait() {
    let mut app = app();
    tick(&mut app);
    ok(&mut app, "monsters.kill_all");
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    // Without the health module, the test says the rat died.
    app.world_mut().write_message(CombatantDied {
        victim: rat,
        faction: CombatFaction::Monster,
        killer: None,
        position: Vec3::ZERO,
    });
    tick(&mut app);
    ok(&mut app, "assert.monsters 0");
    ok(&mut app, "monsters.respawn_now");
    tick(&mut app);
    ok(&mut app, "assert.monsters 1");
}

#[test]
fn experience_is_split_by_damage_with_the_rest_to_the_top_dealer() {
    let dealt = |pairs: &[(&str, u32)]| {
        pairs
            .iter()
            .map(|(who, damage)| (who.to_string(), *damage))
            .collect::<std::collections::BTreeMap<String, u32>>()
    };
    assert_eq!(
        split_xp(25, &dealt(&[("ada", 15), ("bob", 5)])),
        [("ada".to_string(), 19), ("bob".to_string(), 6)]
    );
    assert_eq!(
        split_xp(10, &dealt(&[("ada", 1), ("bob", 1), ("cid", 1)])),
        [
            ("ada".to_string(), 4),
            ("bob".to_string(), 3),
            ("cid".to_string(), 3)
        ]
    );
    assert!(split_xp(10, &dealt(&[])).is_empty());
}
