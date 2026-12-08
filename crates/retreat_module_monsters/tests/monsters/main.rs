//! Monsters with only Bevy and the contract crates: appearing at spots, noticing and winding up,
//! a swing that touches, experience and a drop on death, and coming back after the kind's time.
//! Bodies do not move here (no physics); the testbed's scripts show them walking.

use bevy::prelude::*;
use retreat_engine_api::{
    CastHit, CommandRegistry, LagCaster, NetServerDriven, PhysicsCaster, PhysicsVelocitySet,
    RayCast, RemovePhysicsBody, RetiredEntity, ShapeCast, SimulationRng, SimulationSeed,
    run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_monsters::*;

mod art_zones;
mod burst;
mod sounds;
mod special;
mod special_shapes;

fn kind() -> MonsterKind {
    MonsterKind {
        id: "rat".to_string(),
        name: "Rat".to_string(),
        health: 20,
        speed: 3.0,
        return_speed: None,
        notice_radius: 8.0,
        leash_radius: 15.0,
        attack: MonsterAttack {
            damage: 6,
            reach: 1.5,
            arc_degrees: 90.0,
            windup_seconds: 0.25,
            recover_seconds: 0.5,
            commit_aim: false,
        },
        notice_seconds: 0.0,
        death_seconds: 0.0,
        respawn_seconds: 2.0,
        xp: 25,
        loot_table: Some("rat".to_string()),
        item_level: 2,
        color: [0.5, 0.4, 0.3],
        scale: 0.7,
        size: None,
        model: None,
        ranged: None,
        strike: None,
        sweep: None,
        area: None,
        specials: Vec::new(),
        special_gap_seconds: 0.0,
        boss: false,
        boss_music: false,
        sounds: MonsterSounds::default(),
    }
}

/// A ranged kind (the testbed's cave spider in little): it spits from 11 m, backs away below 4 m
/// and throws a glob at the end of its half-second wind-up.
fn spitter() -> MonsterKind {
    MonsterKind {
        id: "spitter".to_string(),
        name: "Spitter".to_string(),
        notice_radius: 14.0,
        speed: 1.6,
        attack: MonsterAttack {
            damage: 7,
            reach: 11.0,
            arc_degrees: 0.0,
            windup_seconds: 0.5,
            recover_seconds: 0.5,
            commit_aim: false,
        },
        ranged: Some(MonsterRanged {
            keep_distance: 4.0,
            back_speed: 0.5,
            projectile: MonsterProjectile {
                muzzle_forward: 0.375,
                muzzle_side: 0.0,
                muzzle_height: 0.14,
                launch_pitch_degrees: 2.0,
                launch_yaw_degrees: 0.0,
                speed: 9.0,
                radius: 0.09,
                flight: 14.0,
                color: [0.65, 0.95, 0.25],
                glow: 2.5,
            },
        }),
        ..kind()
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

/// The physics casts a flying glob makes: a `rock` body stops it (a wall), else the player `ada`.
fn glob_meets(world: &mut World, _: &ShapeCast) -> Option<CastHit> {
    let (entity, name) = match find(world, "rock") {
        Some(rock) => (rock, "rock"),
        None => (find(world, "ada")?, "ada"),
    };
    Some(CastHit {
        entity,
        name: name.to_string(),
        distance: 0.5,
        point: Vec3::ZERO,
        normal: Vec3::Y,
    })
}

fn no_physics_ray(_: &mut World, _: &RayCast) -> Option<CastHit> {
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
        .insert_resource(SimulationSeed(3))
        .insert_resource(LagCaster {
            ray: no_ray,
            shape: meets_ada,
        })
        .insert_resource(PhysicsCaster {
            ray: no_physics_ray,
            shape: glob_meets,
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
            kinds: vec![kind(), spitter()],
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

/// The same world with a second spot holding the ranged kind.
fn app_with_a_spitter() -> App {
    let mut app = app();
    let mut spots = app.world().resource::<MonsterSpots>().0.clone();
    spots.push(MonsterSpot {
        name: "nest".to_string(),
        kind: "spitter".to_string(),
        feet: Vec3::new(400.0, 0.0, 0.0),
        yaw: 0.0,
    });
    app.world_mut().insert_resource(MonsterSpots(spots));
    let mut areas = app.world().resource::<MapAreas>().0.clone();
    areas[0].min = Vec2::new(350.0, -50.0);
    app.world_mut().insert_resource(MapAreas(areas));
    app
}

#[test]
fn a_ranged_monster_throws_its_glob_at_the_end_of_the_windup_and_it_hurts_what_it_meets() {
    let mut app = app_with_a_spitter();
    tick(&mut app);
    ok(&mut app, "assert.monster_mode nest idle");
    // A player 8 m away, inside its 11 m reach: it winds up where it stands, without turning.
    let ada = player(&mut app, 408.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode nest windup");
    ok(&mut app, "assert.monster_projectiles nest 0");
    let spitter = find(app.world_mut(), "monster_nest_1").unwrap();
    assert_eq!(
        app.world().get::<PhysicsVelocitySet>(spitter).unwrap().0,
        Vec3::ZERO,
        "it stands still through the wind-up"
    );
    // 32 ticks (0.5 s) later the glob leaves, not one tick before.
    ticks(&mut app, 31);
    ok(&mut app, "assert.monster_projectiles nest 0");
    assert!(app.world().resource::<Seen>().hits.is_empty());
    tick(&mut app);
    ok(&mut app, "assert.monster_release nest 32");
    ok(&mut app, "assert.monster_mode nest recover");
    // It left the socket, in front of the monster and at its height, and hurt what it met.
    let glob = find(app.world_mut(), "spit_monster_nest_1_1").expect("a glob");
    let world = app.world();
    let shot = world.get::<Projectile>(glob).expect("the projectile");
    assert_eq!(shot.source, ProjectileSource::Monster);
    assert_eq!(shot.damage, 7);
    assert_eq!(shot.shooter, "monster_nest_1");
    assert!(world.get::<retreat_engine_api::NetPose>(glob).is_some());
    assert_eq!(
        app.world().resource::<Seen>().hits,
        [(ada, 7)],
        "the glob's hit, in the tick it met the player"
    );
}

#[test]
fn a_wall_stops_the_glob_and_nothing_is_hurt() {
    let mut app = app_with_a_spitter();
    tick(&mut app);
    player(&mut app, 408.0);
    // A rock between them: every cast of the glob meets it first.
    app.world_mut()
        .spawn((Name::new("rock"), Transform::from_xyz(405.0, 0.9, 0.0)));
    ticks(&mut app, 1 + 32);
    ok(&mut app, "assert.monster_release nest 32");
    let glob = find(app.world_mut(), "spit_monster_nest_1_1").expect("a glob");
    assert!(
        app.world().get::<Projectile>(glob).unwrap().ended > 0,
        "the glob stopped at the rock"
    );
    assert!(
        app.world().resource::<Seen>().hits.is_empty(),
        "a rock is nothing the spider may hurt"
    );
}

#[test]
fn a_ranged_monster_backs_away_from_a_player_that_comes_too_near() {
    let mut app = app_with_a_spitter();
    tick(&mut app);
    let ada = player(&mut app, 408.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode nest windup");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(402.0, 0.9, 0.0));
    // The wind-up is never cut: it finishes, then it backs away.
    ticks(&mut app, 32 + 32 + 1);
    ok(&mut app, "assert.monster_mode nest back");
    let spitter = find(app.world_mut(), "monster_nest_1").unwrap();
    let velocity = app.world().get::<PhysicsVelocitySet>(spitter).unwrap().0;
    assert!(velocity.x < -0.4, "away from the player: {velocity}");
    assert!(
        (velocity.length() - 0.5).abs() < 1e-3,
        "at its backing speed: {velocity}"
    );
}

#[test]
fn a_far_player_is_not_noticed() {
    let mut app = app();
    tick(&mut app);
    player(&mut app, 520.0);
    ticks(&mut app, 5);
    ok(&mut app, "assert.monster_mode den idle");
}

/// Kills the den's rat in a fresh app after `draws` numbers were drawn from the shared
/// `SimulationRng` (as extraction portals or chests do) and returns its drop's gold.
fn den_drop_after_shared_draws(draws: u32) -> u32 {
    let mut app = app();
    app.world_mut().resource_mut::<LootTables>().tables[0].gold = (1, 90);
    tick(&mut app);
    for _ in 0..draws {
        app.world_mut().resource_mut::<SimulationRng>().0.next_u64();
    }
    let ada = player(&mut app, 520.0);
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    app.world_mut().write_message(HitApplied {
        target: rat,
        attacker: Some(ada),
        amount: 20,
        kind: HitKind::Melee,
        blocked: false,
        remaining: 0,
    });
    app.world_mut().write_message(CombatantDied {
        victim: rat,
        faction: CombatFaction::Monster,
        killer: Some(ada),
        position: Vec3::new(500.0, 0.9, 0.0),
    });
    tick(&mut app);
    let drop = find(app.world_mut(), "loot_drop_den_1").expect("a drop");
    let contents = app
        .world()
        .get::<retreat_gameplay_api::LootPileContents>(drop)
        .expect("its items");
    contents.0.iter().map(|item| item.quantity).sum()
}

#[test]
fn a_kills_drop_does_not_move_when_other_systems_drew_from_the_shared_rng_first() {
    // The drop's own stream (seed, spot, life): portal and chest rolls before the kill change
    // nothing, so a slow browser page and a native run get the same drop.
    let quiet = den_drop_after_shared_draws(0);
    for draws in [1, 2, 7, 30] {
        assert_eq!(
            den_drop_after_shared_draws(draws),
            quiet,
            "{draws} draws first"
        );
    }
    assert!((1..=90).contains(&quiet));
    // And it is the stream's own roll, not a constant: another life or seed may differ.
    let stream = SimulationSeed(3).stream(
        retreat_module_monsters::DROP_STREAM,
        &retreat_module_monsters::drop_stream_key("den", 1),
    );
    assert_ne!(stream, SimulationSeed(4).stream("monsters.drop", "den/1"));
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

/// An app whose dungeon has `tier` and whose rat is a boss when `boss`.
fn app_with(tier: u32, boss: bool) -> App {
    let mut app = app();
    {
        let mut config = app.world_mut().resource_mut::<MonstersConfig>();
        config.strength_per_tier = 1.5;
        config.kinds[0].boss = boss;
    }
    app.world_mut().resource_mut::<MapAreas>().0[0].rules.tier = tier;
    app
}

#[derive(Resource, Default)]
struct Bosses(Vec<BossDefeated>);

fn collect_bosses(mut defeats: MessageReader<BossDefeated>, mut seen: ResMut<Bosses>) {
    seen.0.extend(defeats.read().cloned());
}

fn rat_dies(app: &mut App) {
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    app.world_mut().write_message(CombatantDied {
        victim: rat,
        faction: CombatFaction::Monster,
        killer: None,
        position: Vec3::new(500.0, 0.9, 0.0),
    });
    tick(app);
}

#[test]
fn a_higher_tier_makes_health_stronger_by_the_strength_per_tier() {
    assert_eq!(tier_strength(1.5, 0), 1.0);
    assert_eq!(tier_strength(1.5, 1), 1.0);
    assert_eq!(tier_strength(1.5, 3), 2.25);
    assert_eq!(scaled(20, 2.25), 45);
    assert_eq!(scaled(1, 0.1), 1);
    assert_eq!(scaled(0, 3.0), 0);
    let mut strong = app_with(3, false);
    tick(&mut strong);
    let rat = find(strong.world_mut(), "monster_den_1").unwrap();
    assert_eq!(strong.world().get::<Health>(rat).unwrap().max(), 45);
    // The default (1 per tier) leaves every tier alike.
    let mut plain = app();
    plain.world_mut().resource_mut::<MapAreas>().0[0].rules.tier = 6;
    tick(&mut plain);
    let rat = find(plain.world_mut(), "monster_den_1").unwrap();
    assert_eq!(plain.world().get::<Health>(rat).unwrap().max(), 20);
}

#[test]
fn a_boss_death_clears_its_area_and_it_waits_for_the_reset() {
    let mut app = app_with(1, true);
    app.init_resource::<Bosses>()
        .add_systems(FixedUpdate, collect_bosses.after(GameplaySystems::Rewards));
    tick(&mut app);
    rat_dies(&mut app);
    let defeats = app.world().resource::<Bosses>().0.clone();
    assert_eq!(
        defeats,
        vec![BossDefeated {
            area: AreaId("dungeon".to_string()),
            feet: Vec3::new(500.0, 0.0, 0.0),
        }]
    );
    // Long after a rat's respawn time it is still dead.
    ticks(&mut app, 640);
    ok(&mut app, "assert.monster_dead den");
    // Not even the test command brings it back before the reset.
    ok(&mut app, "monsters.respawn_now");
    ticks(&mut app, 2);
    ok(&mut app, "assert.monster_dead den");
    app.world_mut().write_message(DungeonReset {
        area: AreaId("dungeon".to_string()),
    });
    tick(&mut app);
    tick(&mut app);
    ok(&mut app, "assert.monster_alive den");
    assert!(find(app.world_mut(), "monster_den_2").is_some());
}

#[test]
fn a_reset_replaces_the_living_monsters_and_removes_the_drops_of_that_area_only() {
    let mut app = app();
    tick(&mut app);
    rat_dies(&mut app);
    let drop = find(app.world_mut(), "loot_drop_den_1").expect("a drop");
    ticks(&mut app, 140);
    ok(&mut app, "assert.monster_alive den");
    let second = find(app.world_mut(), "monster_den_2").unwrap();
    // Another area's reset changes nothing.
    app.world_mut().write_message(DungeonReset {
        area: AreaId("elsewhere".to_string()),
    });
    tick(&mut app);
    assert!(app.world().get::<RemovePhysicsBody>(second).is_none());
    app.world_mut().write_message(DungeonReset {
        area: AreaId("dungeon".to_string()),
    });
    tick(&mut app);
    assert!(app.world().get::<RemovePhysicsBody>(second).is_some());
    assert!(
        app.world()
            .get::<retreat_engine_api::RemoveNetEntity>(drop)
            .is_some()
    );
    tick(&mut app);
    assert!(
        find(app.world_mut(), "monster_den_3").is_some(),
        "a fresh one"
    );
}

#[test]
fn a_closed_dungeon_holds_no_monster_until_it_opens() {
    let mut app = app();
    let dungeon = app.world().resource::<MapAreas>().0[0].id.clone();
    app.world_mut()
        .resource_mut::<ClosedDungeons>()
        .0
        .insert(dungeon);
    ticks(&mut app, 4);
    assert!(
        find(app.world_mut(), "monster_den_1").is_none(),
        "no monster"
    );
    ok(&mut app, "assert.monsters 0");
    app.world_mut().resource_mut::<ClosedDungeons>().0.clear();
    tick(&mut app);
    ok(&mut app, "assert.monster_alive den");
}

/// A stand-in for the health module: every requested hit is applied (and noted for bites).
fn apply_hits(mut requested: MessageReader<HitRequested>, mut applied: MessageWriter<HitApplied>) {
    for hit in requested.read() {
        applied.write(HitApplied {
            target: hit.target,
            attacker: hit.attacker,
            amount: hit.amount,
            kind: hit.kind,
            blocked: false,
            remaining: 0,
        });
    }
}

fn clip(name: &str, seconds: f32) -> MonsterClip {
    MonsterClip {
        name: name.to_string(),
        seconds,
    }
}

/// A rat with the giant rat's clips, size, half-second bite and notice.
fn giant_rat() -> MonsterKind {
    MonsterKind {
        return_speed: Some(1.5),
        notice_seconds: 0.6,
        death_seconds: 1.2,
        attack: MonsterAttack {
            windup_seconds: 0.5,
            recover_seconds: 0.6,
            ..kind().attack
        },
        size: Some(CharacterSize {
            radius: 0.32,
            height: 0.651,
            eye_height: 0.45,
        }),
        model: Some(MonsterModel {
            path: "models/monsters/giant_rat/giant_rat_skinned.glb".to_string(),
            scale: 1.0,
            yaw: std::f32::consts::PI,
            clips_file: Some("models/monsters/giant_rat/giant_rat_animations.glb".to_string()),
            masks: vec![retreat_engine_api::BoneMask {
                name: "head".to_string(),
                joints: vec!["head".to_string()],
            }],
            clips: MonsterClips {
                idle: clip("idle", 3.0),
                walk: MonsterGait {
                    clip: clip("walk", 0.3667),
                    speed: Some(1.5),
                },
                run: Some(MonsterGait {
                    clip: clip("run", 0.3333),
                    speed: Some(4.5),
                }),
                walk_back: None,
                walk_from: 0.3,
                run_from: 3.0,
                specials: Vec::new(),
                attack: Some(MonsterAttackClip {
                    clip: clip("bite", 1.1),
                    hit_seconds: 0.5,
                }),
                hit: Some(MonsterHitClip {
                    clip: clip("hit", 0.3333),
                    moving_mask: Some("head".to_string()),
                }),
                notice: Some(clip("notice", 0.6)),
                death: Some(clip("death", 1.2)),
                crossfade_seconds: 0.15,
            },
            tinted: false,
            glow: None,
        }),
        ..kind()
    }
}

fn rat_app() -> App {
    let mut app = app();
    app.insert_resource(MonstersConfig {
        kinds: vec![giant_rat()],
        ..Default::default()
    })
    .add_systems(FixedUpdate, apply_hits.in_set(GameplaySystems::Damage));
    app
}

#[test]
fn a_kind_with_its_own_size_gets_a_body_of_that_size_standing_on_its_spot() {
    let mut app = rat_app();
    tick(&mut app);
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    let y = app.world().get::<Transform>(rat).unwrap().translation.y;
    assert!((y - 0.3255).abs() < 1e-4, "middle of a 0.651 m body: {y}");
    let body = app
        .world()
        .get::<retreat_engine_api::PhysicsBody>(rat)
        .unwrap()
        .clone();
    assert_eq!(
        body,
        retreat_engine_api::PhysicsBody::character(
            CharacterSize {
                radius: 0.32,
                height: 0.651,
                eye_height: 0.45
            }
            .capsule_half_height(),
            0.32
        )
    );
}

#[test]
fn from_rest_it_notices_for_its_notice_time_then_chases_and_walks_home() {
    let mut app = rat_app();
    tick(&mut app);
    let ada = player(&mut app, 505.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den notice");
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    assert_eq!(
        app.world().get::<PhysicsVelocitySet>(rat).unwrap().0,
        Vec3::ZERO,
        "stands while noticing"
    );
    // 0.6 s = 39 ticks of noticing (38.4 rounded up).
    ticks(&mut app, 38);
    ok(&mut app, "assert.monster_mode den notice");
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den chase");
    // Beyond its leash (the body does not move here: put it there) it walks home.
    app.world_mut()
        .entity_mut(rat)
        .insert(Transform::from_xyz(516.0, 0.33, 0.0));
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(520.0, 0.9, 0.0));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den return");
    let velocity = app.world().get::<PhysicsVelocitySet>(rat).unwrap().0;
    assert!(
        (velocity.length() - 1.5).abs() < 1e-4,
        "walks home at its return speed: {velocity}"
    );
}

#[test]
fn the_bite_lands_at_the_end_of_the_windup_not_one_tick_before() {
    let mut app = rat_app();
    tick(&mut app);
    let ada = player(&mut app, 501.0);
    ticks(&mut app, 40);
    ok(&mut app, "assert.monster_mode den chase");
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den windup");
    // 0.5 s = 32 ticks: nothing after 31, the bite at 32.
    ticks(&mut app, 31);
    assert!(app.world().resource::<Seen>().hits.is_empty());
    assert!(run_command_line(app.world_mut(), "assert.monster_bite den 32").is_err());
    tick(&mut app);
    assert_eq!(app.world().resource::<Seen>().hits, [(ada, 6)]);
    ok(&mut app, "assert.monster_bite den 32");
    assert!(run_command_line(app.world_mut(), "assert.monster_bite den 31").is_err());
    ok(&mut app, "assert.monster_mode den recover");
}

#[test]
fn a_dead_monster_stays_for_its_death_clip_then_goes() {
    let mut app = rat_app();
    tick(&mut app);
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    app.world_mut().entity_mut(rat).insert(Health::full(20));
    let mut health = *app.world().get::<Health>(rat).unwrap();
    health.apply_damage(20);
    app.world_mut().entity_mut(rat).insert(health);
    app.world_mut().write_message(CombatantDied {
        victim: rat,
        faction: CombatFaction::Monster,
        killer: None,
        position: Vec3::new(500.0, 0.33, 0.0),
    });
    tick(&mut app);
    ok(&mut app, "assert.monster_dead den");
    ok(&mut app, "assert.monsters_seen 0");
    let world = app.world();
    assert!(world.get::<retreat_engine_api::Intangible>(rat).is_some());
    assert!(
        world.get::<RemovePhysicsBody>(rat).is_none(),
        "stays for 1.2 s"
    );
    // 1.2 s = 77 ticks.
    ticks(&mut app, 76);
    assert!(app.world().get::<RemovePhysicsBody>(rat).is_none());
    tick(&mut app);
    assert!(app.world().get::<RemovePhysicsBody>(rat).is_some());
}

#[test]
fn the_animation_commands_pose_freeze_and_assert_clips() {
    let mut app = rat_app();
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_clip den base idle");
    ok(&mut app, "assert.monster_clip den head nothing");
    ok(&mut app, "monsters.pose den bite 0.5");
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    app.world_mut().run_schedule(Update);
    let visual = app
        .world()
        .get::<retreat_engine_api::CharacterVisual>(rat)
        .unwrap()
        .clone();
    assert_eq!(visual.clips.len(), 1);
    assert_eq!(
        (visual.clips[0].clip.as_str(), visual.clips[0].time),
        ("bite", Some(0.5))
    );
    assert_eq!(
        visual.animation.clips_from.as_deref(),
        Some("models/monsters/giant_rat/giant_rat_animations.glb")
    );
    // An untinted model keeps its own colors.
    assert!(
        app.world()
            .get::<retreat_engine_api::EntityColor>(rat)
            .is_none()
    );
    ok(&mut app, "monsters.pose all off");
    ok(&mut app, "monsters.freeze den on");
    ok(&mut app, "monsters.freeze den off");
    assert!(run_command_line(app.world_mut(), "monsters.pose nowhere bite").is_err());
    assert!(run_command_line(app.world_mut(), "assert.monster_clip den base run").is_err());
}

#[test]
fn invalid_model_data_is_reported() {
    let mut bad = giant_rat();
    if let Some(model) = &mut bad.model {
        if let Some(attack) = &mut model.clips.attack {
            attack.hit_seconds = 2.0;
        }
        if let Some(hit) = &mut model.clips.hit {
            hit.moving_mask = Some("tail".to_string());
        }
    }
    let config = MonstersConfig {
        kinds: vec![bad],
        ..Default::default()
    };
    let problems = config.problems().join("\n");
    assert!(problems.contains("hit time 2"), "{problems}");
    assert!(problems.contains("hit mask `tail`"), "{problems}");
}

#[test]
fn a_monster_that_loses_health_flashes_and_its_first_sight_does_not() {
    use retreat_engine_api::HitFlash;
    let mut app = app();
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    let rat = find(app.world_mut(), "monster_den_1").expect("spawned");
    assert!(app.world().get::<HitFlash>(rat).is_none());
    app.world_mut()
        .get_mut::<Health>(rat)
        .expect("health")
        .apply_damage(5);
    app.world_mut().run_schedule(Update);
    assert!(app.world().get::<HitFlash>(rat).is_some());
}

/// The Hollow Miner's Pickaxe Swing in little: the tip lands 1.24 m ahead, a little to its right.
fn striker() -> MonsterKind {
    MonsterKind {
        id: "striker".to_string(),
        attack: MonsterAttack {
            reach: 1.24,
            arc_degrees: 0.0,
            windup_seconds: 1.1,
            recover_seconds: 0.8,
            ..kind().attack
        },
        strike: Some(MonsterStrike {
            forward: 1.24,
            side: -0.16,
            radius: 0.45,
        }),
        ..kind()
    }
}

/// How far `point` is from the swept segment of a swing from `origin` (horizontal).
fn distance_from_sweep(shape: SwingShape, origin: Vec3, point: Vec3) -> f32 {
    let along = (point - origin).dot(shape.forward).clamp(0.0, shape.reach);
    (origin + shape.forward * along).xz().distance(point.xz())
}

#[test]
fn a_committed_strike_sweeps_to_its_spot_and_a_side_step_leaves_it() {
    let miner = striker();
    assert_eq!(
        miner.strike.unwrap().problems("striker"),
        Vec::<String>::new()
    );
    // Facing -Z (yaw 0): forward -Z, left -X.
    let (forward, right) = horizontal_axes(0.0);
    let shape = swing_shape(&miner, forward, -right);
    assert_eq!((shape.rays, shape.arc_degrees), (1, 0.0));
    let spot = Vec3::new(0.16, 0.0, -1.24);
    assert!((shape.reach - spot.length()).abs() < 1e-4, "{shape:?}");
    assert!(shape.forward.distance(spot.normalize()) < 1e-4, "{shape:?}");
    let player_radius = 0.35;
    let hit_reach = shape.radius + player_radius;
    // A player standing where the miner aimed is hit.
    assert!(distance_from_sweep(shape, Vec3::ZERO, Vec3::new(0.0, 0.0, -1.1)) < hit_reach);
    // One metre aside (what a side-step in the 1.1 s telegraph covers easily) it is not.
    for aside in [-1.0, 1.0] {
        let moved = Vec3::new(aside, 0.0, -1.1);
        assert!(
            distance_from_sweep(shape, Vec3::ZERO, moved) > hit_reach,
            "{aside}: {shape:?}"
        );
    }
    // A plain melee kind keeps its arc swing.
    let arc = swing_shape(&kind(), forward, -right);
    assert_eq!((arc.arc_degrees, arc.reach, arc.radius), (90.0, 1.8, 0.3));
}

#[test]
fn invalid_strike_data_is_reported() {
    let mut bad = striker();
    bad.strike = Some(MonsterStrike {
        forward: 0.0,
        side: f32::NAN,
        radius: -1.0,
    });
    bad.ranged = spitter().ranged;
    let config = MonstersConfig {
        kinds: vec![bad],
        ..Default::default()
    };
    let problems = config.problems().join("\n");
    for expected in [
        "strike.forward",
        "strike.radius",
        "strike.side",
        "both `ranged` and `strike`",
    ] {
        assert!(problems.contains(expected), "{expected}: {problems}");
    }
}

#[test]
fn a_striker_keeps_the_aim_it_wound_up_with_while_the_player_steps_aside() {
    let mut app = app();
    app.world_mut().insert_resource(MonstersConfig {
        kinds: vec![MonsterKind {
            id: "rat".to_string(),
            ..striker()
        }],
        ..Default::default()
    });
    tick(&mut app);
    let ada = player(&mut app, 501.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den windup");
    let miner = find(app.world_mut(), "monster_den_1").unwrap();
    let aimed = app.world().get::<LookAngles>(miner).unwrap().yaw;
    // The player steps aside: the striker does not turn after it.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(501.0, 0.9, 2.0));
    ticks(&mut app, 60);
    ok(&mut app, "assert.monster_mode den windup");
    assert_eq!(app.world().get::<LookAngles>(miner).unwrap().yaw, aimed);
    // 1.1 s is 71 ticks at 64 Hz: the hit lands in the wind-up's last tick, still on that aim.
    ticks(&mut app, 11);
    ok(&mut app, "assert.monster_mode den recover");
    assert_eq!(app.world().get::<LookAngles>(miner).unwrap().yaw, aimed);
}

#[test]
fn a_sweep_crosses_its_own_arc_out_to_the_tip_and_commits_its_aim() {
    let mut cleaver = kind();
    cleaver.sweep = Some(MonsterSweep {
        from_degrees: 115.0,
        to_degrees: -31.0,
        reach: 1.25,
    });
    cleaver.attack.reach = 1.2;
    // Facing -Z, its left is -X.
    let shape = swing_shape(&cleaver, Vec3::NEG_Z, Vec3::NEG_X);
    assert!((shape.arc_degrees - 146.0).abs() < 1e-4);
    // The arc's middle is 42 degrees to its left.
    let middle = 42.0_f32.to_radians();
    let want = Vec3::NEG_Z * middle.cos() + Vec3::NEG_X * middle.sin();
    assert!(shape.forward.distance(want) < 1e-5, "{}", shape.forward);
    assert!(
        (shape.reach + shape.radius - 1.25).abs() < 1e-5,
        "the ball's edge at the tip"
    );
    assert!(
        shape.rays >= 13,
        "a ball every 12 degrees or less: {}",
        shape.rays
    );
    let config = MonstersConfig {
        kinds: vec![cleaver.clone()],
        ..Default::default()
    };
    assert_eq!(config.problems(), Vec::<String>::new());
    // It commits its aim like a strike: it does not turn through the wind-up.
    let mut app = app();
    app.insert_resource(config);
    tick(&mut app);
    let ada = player(&mut app, 501.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den windup");
    let rat = find(app.world_mut(), "monster_den_1").expect("the monster");
    let yaw = app.world().get::<LookAngles>(rat).unwrap().yaw;
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(500.0, 0.9, 1.0));
    ticks(&mut app, 10);
    assert_eq!(app.world().get::<LookAngles>(rat).unwrap().yaw, yaw);
    // Bad data is named.
    let mut bad = cleaver;
    bad.attack.reach = 2.0;
    bad.sweep = Some(MonsterSweep {
        from_degrees: -10.0,
        to_degrees: 20.0,
        reach: 1.25,
    });
    let problems = MonstersConfig {
        kinds: vec![bad],
        ..Default::default()
    }
    .problems()
    .join(
        "
",
    );
    for expected in ["sweep needs from_degrees above", "beyond sweep.reach"] {
        assert!(problems.contains(expected), "{expected}: {problems}");
    }
}
