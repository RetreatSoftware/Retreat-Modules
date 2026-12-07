//! An area kind (the Crystal Crawler's Crystal Burst in little): the burst lands at the end of its
//! wind-up on everyone inside its circle, not on a player who stepped out or stands behind a wall,
//! then cools down; the telegraph shows during the wind-up, fragments fly at the hit, and glow
//! curves drive the model's materials.

use bevy::prelude::*;
use retreat_engine_api::{
    CastHit, MaterialGlow, PhysicsCaster, RayCast, ShapeCast, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_monsters::*;

use super::{apply_hits, find, giant_rat, kind, ok, player, tick, ticks};

/// A burster: winds up 1.4 s (90 ticks) when a player is within 2 m, bursts 2.5 m around its feet,
/// then waits 3 s.
fn burster() -> MonsterKind {
    MonsterKind {
        id: "rat".to_string(),
        attack: MonsterAttack {
            damage: 9,
            reach: 2.0,
            arc_degrees: 0.0,
            windup_seconds: 1.4,
            recover_seconds: 0.9,
            commit_aim: false,
        },
        area: Some(MonsterArea {
            radius: 2.5,
            cooldown_seconds: 3.0,
            telegraph: MonsterTelegraph {
                color: [0.5, 0.8, 1.0],
                opacity: 0.25,
                rim: 0.12,
            },
            fragments: MonsterFragments {
                from_forward: -0.135,
                from_side: 0.0,
                from_height: 0.61,
                count: 8,
                speed: 6.0,
                pitch_degrees: 15.0,
                radius: 0.06,
                flight: 2.5,
                color: [0.6, 0.85, 1.0],
                glow: 3.0,
            },
        }),
        ..kind()
    }
}

fn burster_app(kind: MonsterKind) -> App {
    let mut app = super::app();
    app.insert_resource(MonstersConfig {
        kinds: vec![kind],
        ..Default::default()
    })
    .add_systems(FixedUpdate, apply_hits.in_set(GameplaySystems::Damage));
    app
}

/// Until the monster is winding up (the tick it began).
fn until_windup(app: &mut App) {
    for _ in 0..200 {
        tick(app);
        if run_command_line(app.world_mut(), "assert.monster_mode den windup").is_ok() {
            return;
        }
    }
    panic!("it never wound up");
}

fn hits(app: &App) -> Vec<(Entity, u32)> {
    app.world().resource::<super::Seen>().hits.clone()
}

#[test]
fn the_burst_hurts_everyone_inside_at_the_wind_ups_last_tick_not_one_before() {
    let mut app = burster_app(burster());
    tick(&mut app);
    let ada = player(&mut app, 501.5);
    until_windup(&mut app);
    // The tick the wind-up began counts as its first: 89 more ticks without a hit, the 90th hits.
    ticks(&mut app, 89);
    assert!(hits(&app).is_empty());
    assert!(run_command_line(app.world_mut(), "assert.monster_release den 90").is_err());
    tick(&mut app);
    assert_eq!(hits(&app), [(ada, 9)]);
    ok(&mut app, "assert.monster_release den 90");
    ok(&mut app, "assert.monster_bite den 90");
    ok(&mut app, "assert.monster_mode den recover");
}

#[test]
fn a_player_who_leaves_the_circle_during_the_wind_up_is_safe() {
    let mut app = burster_app(burster());
    tick(&mut app);
    let ada = player(&mut app, 501.5);
    until_windup(&mut app);
    // Out to 2.6 m: just beyond the 2.5 m circle.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(502.6, 0.9, 0.0));
    ticks(&mut app, 90);
    ok(&mut app, "assert.monster_release den 90");
    assert!(hits(&app).is_empty(), "{:?}", hits(&app));
}

/// A `pillar` body stands in every ray (a wall between the monster and the player).
fn pillar_ray(world: &mut World, _: &RayCast) -> Option<CastHit> {
    let entity = find(world, "pillar")?;
    Some(CastHit {
        entity,
        name: "pillar".to_string(),
        distance: 0.4,
        point: Vec3::ZERO,
        normal: Vec3::X,
    })
}

fn no_shape(_: &mut World, _: &ShapeCast) -> Option<CastHit> {
    None
}

#[test]
fn a_wall_between_the_monster_and_a_player_inside_the_circle_shields_it() {
    let mut app = burster_app(burster());
    app.insert_resource(PhysicsCaster {
        ray: pillar_ray,
        shape: no_shape,
    });
    tick(&mut app);
    player(&mut app, 501.5);
    app.world_mut()
        .spawn((Name::new("pillar"), Transform::from_xyz(500.8, 0.9, 0.0)));
    until_windup(&mut app);
    ticks(&mut app, 90);
    ok(&mut app, "assert.monster_release den 90");
    assert!(hits(&app).is_empty(), "{:?}", hits(&app));
}

#[test]
fn after_a_burst_it_stands_through_its_cooldown_then_bursts_again() {
    let mut app = burster_app(burster());
    tick(&mut app);
    player(&mut app, 501.5);
    until_windup(&mut app);
    ticks(&mut app, 90);
    // Recovery 0.9 s (58 ticks), then it stands facing the player: the cooldown is 3 s (192 ticks)
    // from the burst.
    ticks(&mut app, 100);
    ok(&mut app, "assert.monster_mode den chase");
    ticks(&mut app, 80);
    ok(&mut app, "assert.monster_mode den chase");
    ticks(&mut app, 20);
    ok(&mut app, "assert.monster_mode den windup");
}

#[test]
fn the_telegraph_shows_through_the_wind_up_and_fragments_fly_at_the_burst() {
    let mut app = burster_app(burster());
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    player(&mut app, 501.5);
    ok(&mut app, "assert.monster_telegraph den gone");
    until_windup(&mut app);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_telegraph den shown");
    let circle = find(app.world_mut(), "monster_den_1/telegraph_circle").expect("circle");
    let disc = *app
        .world()
        .get::<retreat_engine_api::DiscVisual>(circle)
        .unwrap();
    assert_eq!((disc.radius, disc.inner_radius), (2.5, 0.0));
    let feet_y = app.world().get::<Transform>(circle).unwrap().translation.y;
    assert!(feet_y > 0.0 && feet_y < 0.1, "on the floor: {feet_y}");
    ok(&mut app, "assert.monster_fragments den 0");
    ticks(&mut app, 90);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_telegraph den gone");
    ok(&mut app, "assert.monster_fragments den 8");
}

#[test]
fn invalid_area_data_is_reported() {
    let mut bad = burster();
    let mut area = bad.area.unwrap();
    area.radius = 1.5;
    area.fragments.count = 0;
    area.telegraph.opacity = 2.0;
    bad.area = Some(area);
    bad.strike = Some(MonsterStrike {
        forward: 1.0,
        side: 0.0,
        radius: 0.4,
    });
    let config = MonstersConfig {
        kinds: vec![bad],
        ..Default::default()
    };
    let problems = config.problems().join("\n");
    for expected in [
        "attack.reach 2 is beyond area.radius 1.5",
        "fragments.count",
        "telegraph.opacity",
        "`area` with `ranged` or `strike`",
    ] {
        assert!(problems.contains(expected), "{expected}: {problems}");
    }
}

/// A giant rat whose eyes and crystals follow glow curves: 30 frames a second, the bite peaks at
/// its hit (0.5 s), death goes dark.
fn glowing_rat() -> MonsterKind {
    let mut rat = giant_rat();
    let model = rat.model.as_mut().unwrap();
    let bite: Vec<f32> = (0..=33)
        .map(|frame| if frame == 15 { 1.0 } else { 0.0 })
        .collect();
    let death: Vec<f32> = (0..=36).map(|frame| -(frame as f32 / 36.0)).collect();
    model.glow = Some(MonsterGlow {
        fps: 30.0,
        curves: vec![("bite".to_string(), bite), ("death".to_string(), death)],
        full_materials: vec!["crystal".to_string()],
        dark_materials: vec!["eyes".to_string()],
        full_factor: 3.0,
        own_curves: Vec::new(),
    });
    rat
}

#[test]
fn glow_curves_drive_the_materials_peak_at_the_hit_and_go_dark_in_death() {
    let mut app = burster_app(glowing_rat());
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    app.world_mut().run_schedule(Update);
    // Idle has no curve: its own glow.
    ok(&mut app, "assert.monster_glow den crystal 0.99 1.01");
    ok(&mut app, "assert.monster_glow den eyes 0.99 1.01");
    ok(&mut app, "monsters.pose den bite 0.5");
    app.world_mut().run_schedule(Update);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_glow den crystal 2.99 3.01");
    ok(&mut app, "assert.monster_glow den eyes 0.99 1.01");
    ok(&mut app, "monsters.pose den death 1.2");
    app.world_mut().run_schedule(Update);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_glow den crystal 0.0 0.01");
    ok(&mut app, "assert.monster_glow den eyes 0.0 0.01");
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    assert!(app.world().get::<MaterialGlow>(rat).is_some());
}

#[test]
fn a_glow_curve_is_sampled_between_frames_and_mixed_by_weight() {
    let glow = MonsterGlow {
        fps: 10.0,
        curves: vec![
            ("a".to_string(), vec![0.0, 1.0]),
            ("b".to_string(), vec![-1.0]),
        ],
        full_materials: vec!["m".to_string()],
        dark_materials: Vec::new(),
        full_factor: 3.0,
        own_curves: Vec::new(),
    };
    assert_eq!(glow.sample("a", 0.05), Some(0.5));
    assert_eq!(
        glow.sample("a", 9.0),
        Some(1.0),
        "held after the last frame"
    );
    assert_eq!(glow.sample("none", 0.0), None);
    let mixed = glow_curve_value(
        &glow,
        &[("a".to_string(), 0.5, 0.1), ("b".to_string(), 0.5, 0.0)],
    );
    assert!(mixed.abs() < 1e-6, "{mixed}");
    assert_eq!(glow.factors(1.0), (3.0, 1.0));
    assert_eq!(glow.factors(0.5), (2.0, 1.0));
    assert_eq!(glow.factors(-0.5), (0.5, 0.5));
}

#[test]
fn a_material_with_its_own_curves_follows_them_not_the_shared_one() {
    let glow = MonsterGlow {
        fps: 10.0,
        curves: vec![("a".to_string(), vec![1.0])],
        full_materials: vec!["shared".to_string()],
        dark_materials: Vec::new(),
        full_factor: 3.0,
        own_curves: vec![
            MonsterMaterialCurves {
                material: "gem".to_string(),
                curves: vec![
                    ("a".to_string(), vec![0.0, 0.5]),
                    ("death".to_string(), vec![-1.0]),
                ],
            },
            MonsterMaterialCurves {
                material: "eyes".to_string(),
                curves: vec![("a".to_string(), vec![-0.5])],
            },
        ],
    };
    assert_eq!(glow.problems("glow"), Vec::<String>::new());
    let playing = [("a".to_string(), 1.0, 0.1)];
    assert_eq!(glow_curve_value(&glow, &playing), 1.0);
    assert_eq!(
        glow.own_factors(&playing),
        [("gem".to_string(), 2.0), ("eyes".to_string(), 0.5)]
    );
    let dying = [("death".to_string(), 1.0, 0.3)];
    assert_eq!(glow.own_factors(&dying)[0], ("gem".to_string(), 0.0));
    let mut bad = glow.clone();
    bad.own_curves[1].curves[0].1 = vec![1.5];
    assert!(bad.problems("glow").join(" ").contains("eyes"));
}
