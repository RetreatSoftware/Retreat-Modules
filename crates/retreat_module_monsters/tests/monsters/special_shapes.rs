//! The shapes of a special beyond circles on marks (2026-12-07, the Crystal Behemoth): a frontal
//! box, spots that hit one after another, a growing shockwave, and a kind with several specials.

use bevy::prelude::*;
use retreat_engine_api::{CastHit, PhysicsCaster, RayCast, run_command_line};
use retreat_module_monsters::*;

use super::special::{burrower, burrower_app, hits, named_player, no_shape};
use super::{find, ok, tick, ticks};

/// The burrower's special without its move: 2 s to the hit, 1.2 s recovery, a 3 to 10 m band.
fn plain() -> MonsterSpecial {
    let mut special = burrower().specials[0];
    special.relocate = None;
    special
}

fn with_specials(specials: Vec<MonsterSpecial>) -> MonsterKind {
    MonsterKind {
        specials,
        ..burrower()
    }
}

/// A slam: one spot 2 m ahead, a 3 m by 3 m box round it (x 500.5 to 503.5, z -1.5 to 1.5).
fn slam() -> MonsterSpecial {
    MonsterSpecial {
        min_range: 2.0,
        max_range: 4.0,
        aim: MonsterSpecialAim::Ahead { distance: 2.0 },
        area: MonsterSpecialArea::Box {
            length: 3.0,
            width: 3.0,
        },
        ..plain()
    }
}

/// Ada at 503 (3 m ahead), Bea beside the box; Ada steps to `ada_then` before the hit.
fn slam_hits(ada_then: Vec3) -> Vec<(Entity, u32)> {
    let mut app = burrower_app(with_specials(vec![slam()]));
    tick(&mut app);
    let ada = named_player(&mut app, "ada", Vec3::new(503.0, 0.9, 0.0));
    named_player(&mut app, "bea", Vec3::new(503.0, 0.9, 1.8));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den special");
    app.world_mut().run_schedule(Update);
    // The box's fill counts as its one area.
    ok(&mut app, "assert.monster_marks den 1");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_translation(ada_then));
    ticks(&mut app, 127);
    assert!(hits(&app).is_empty(), "not one tick before the hit");
    tick(&mut app);
    ok(&mut app, "assert.monster_releases den 128");
    hits(&app)
}

#[test]
fn a_slam_hurts_who_stands_in_its_box_at_the_hit_and_a_step_out_of_it_dodges() {
    let stayed = slam_hits(Vec3::new(503.0, 0.9, 0.0));
    assert_eq!(
        stayed.len(),
        1,
        "Ada only, Bea is beside the box: {stayed:?}"
    );
    assert!(slam_hits(Vec3::new(503.0, 0.9, 1.7)).is_empty());
}

#[test]
fn a_box_lies_along_the_line_from_the_feet_through_its_spot() {
    let feet = Vec3::ZERO;
    let spot = Vec3::new(2.0, 0.0, 0.0);
    assert!(in_special_box(
        feet,
        spot,
        3.0,
        2.0,
        Vec3::new(3.4, 0.0, 0.9)
    ));
    assert!(!in_special_box(
        feet,
        spot,
        3.0,
        2.0,
        Vec3::new(3.6, 0.0, 0.0)
    ));
    assert!(!in_special_box(
        feet,
        spot,
        3.0,
        2.0,
        Vec3::new(2.0, 0.0, 1.1)
    ));
    assert!((special_box_yaw(feet, spot) - std::f32::consts::FRAC_PI_2).abs() < 1e-5);
}

/// An eruption: Ada's feet marked and two extras on her line (504, 506, 508), 0.9 m circles, each
/// spot 0.25 s (16 ticks) after the one nearer the monster.
fn eruption() -> MonsterSpecial {
    MonsterSpecial {
        radius: 0.9,
        spots: Some(MonsterSpecialSpots {
            max_marked: 1,
            extra_per_mark: 2,
            spacing: 2.0,
        }),
        stagger_seconds: 0.25,
        ..plain()
    }
}

#[test]
fn erupting_spots_hit_one_after_another_nearest_first_and_each_player_once() {
    let mut app = burrower_app(with_specials(vec![eruption()]));
    tick(&mut app);
    let ada = named_player(&mut app, "ada", Vec3::new(506.0, 0.9, 0.0));
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_marks den 3");
    ticks(&mut app, 128);
    ok(&mut app, "assert.monster_releases den 128");
    assert!(hits(&app).is_empty(), "the first spot (504) misses Ada");
    ticks(&mut app, 16);
    assert_eq!(hits(&app), [(ada, 14)], "her own spot at tick 144");
    // She steps onto the last spot (508): already hurt by this special, not again.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(508.0, 0.9, 0.0));
    ticks(&mut app, 16);
    ok(&mut app, "assert.monster_releases den 128 144 160");
    assert_eq!(hits(&app).len(), 1);
}

#[test]
fn staggered_spots_are_ordered_nearest_the_monster_first() {
    let special = eruption();
    let spots = spots_in_order(&special, Vec3::ZERO, &[Vec3::new(6.0, 0.0, 0.0)]);
    let xs: Vec<f32> = spots.iter().map(|spot| spot.x.round()).collect();
    assert_eq!(xs, [4.0, 6.0, 8.0]);
    assert!((spot_hit_seconds(&special, 2) - 2.5).abs() < 1e-6);
    assert!((special.last_hit_seconds() - 2.5).abs() < 1e-6);
}

fn wave() -> MonsterShockwave {
    MonsterShockwave {
        speed: 7.0,
        width: 0.6,
        clear_height: 0.35,
        color: [0.4, 0.9, 1.0],
        opacity: 0.7,
    }
}

/// Resonance: a ring from its own feet at the hit, 7 m/s out to 7 m.
fn resonance() -> MonsterSpecial {
    MonsterSpecial {
        min_range: 2.0,
        max_range: 7.0,
        radius: 7.0,
        aim: MonsterSpecialAim::Itself,
        area: MonsterSpecialArea::Shockwave(wave()),
        ..plain()
    }
}

/// Every ray meets the `rock` when there is one (a wall round the monster).
fn rock_ray(world: &mut World, ray: &RayCast) -> Option<CastHit> {
    let entity = find(world, "rock")?;
    Some(CastHit {
        entity,
        name: "rock".to_string(),
        distance: 0.3,
        point: ray.origin,
        normal: Vec3::X,
    })
}

/// Ada 5 m away: the front reaches her 0.71 s (46 ticks) after the hit at 128. `jump` lifts her
/// feet 0.5 m from tick 165 to 185; `wall` puts a rock between.
fn resonance_hits(jump: bool, wall: bool) -> Vec<(Entity, u32)> {
    let mut app = burrower_app(with_specials(vec![resonance()]));
    if wall {
        app.insert_resource(PhysicsCaster {
            ray: rock_ray,
            shape: no_shape,
        });
        app.world_mut()
            .spawn((Name::new("rock"), Transform::from_xyz(502.5, 0.9, 0.0)));
    }
    tick(&mut app);
    let ada = named_player(&mut app, "ada", Vec3::new(505.0, 0.9, 0.0));
    tick(&mut app);
    ticks(&mut app, 128);
    ok(&mut app, "assert.monster_releases den 128");
    ticks(&mut app, 36);
    if jump {
        app.world_mut()
            .entity_mut(ada)
            .insert(Transform::from_xyz(505.0, 1.4, 0.0));
    }
    ticks(&mut app, 9);
    assert!(
        hits(&app).is_empty(),
        "the front is not at 5 m before tick 174"
    );
    ticks(&mut app, 20);
    if !jump && !wall {
        ok(&mut app, "assert.monster_releases den 128 174");
    }
    hits(&app)
}

#[test]
fn a_shockwave_hurts_when_its_front_passes_unless_jumped_or_behind_a_wall() {
    assert_eq!(resonance_hits(false, false).len(), 1);
    assert!(resonance_hits(true, false).is_empty(), "jumped over it");
    assert!(resonance_hits(false, true).is_empty(), "the rock shields");
}

#[test]
fn a_shockwave_front_grows_from_the_hit_and_its_band_is_low_and_thin() {
    let wave = wave();
    assert_eq!(shockwave_front(&wave, 7.0, -0.01), None);
    assert!((shockwave_front(&wave, 7.0, 0.5).unwrap() - 3.5).abs() < 1e-5);
    assert_eq!(shockwave_front(&wave, 7.0, 1.01), None);
    let centre = Vec3::ZERO;
    assert!(shockwave_reaches(
        &wave,
        centre,
        3.5,
        Vec3::new(3.2, 0.0, 0.0)
    ));
    assert!(!shockwave_reaches(
        &wave,
        centre,
        3.5,
        Vec3::new(2.8, 0.0, 0.0)
    ));
    assert!(!shockwave_reaches(
        &wave,
        centre,
        3.5,
        Vec3::new(3.6, 0.0, 0.0)
    ));
    assert!(!shockwave_reaches(
        &wave,
        centre,
        3.5,
        Vec3::new(3.2, 0.4, 0.0)
    ));
}

#[test]
fn erupting_crystals_rise_from_below_the_ground_then_stand_then_go() {
    let crystals = MonsterCrystals {
        count: 4,
        height: 1.6,
        width: 0.4,
        rise_seconds: 0.25,
        rest_seconds: 0.8,
        color: [0.4, 0.9, 1.0],
        glow: 2.0,
    };
    assert!(rising_crystals(&crystals, 0.9, -0.01).is_empty());
    // The middle shard's tip: half its height up its own (slightly leaning) axis.
    let top = |pieces: &[RockPiece]| {
        (pieces[0].offset + pieces[0].rotation * Vec3::Y * (pieces[0].size.y / 2.0)).y
    };
    let early = rising_crystals(&crystals, 0.9, 0.02);
    let risen = rising_crystals(&crystals, 0.9, 0.25);
    assert_eq!(risen.len(), 4);
    assert!(top(&early) < top(&risen));
    assert!(
        (1.55..=1.6).contains(&top(&risen)),
        "the tallest shard's tip near the full height, never above it: {}",
        top(&risen)
    );
    assert_eq!(rising_crystals(&crystals, 0.9, 1.05).len(), 0);
}

#[test]
fn the_first_ready_special_whose_band_holds_the_target_is_picked() {
    let specials = [eruption(), resonance()];
    // At 5 m both bands hold the target: the first in the list.
    assert_eq!(pick_special(&specials, &[], 0, 5.0), Some(0));
    // The first cooling down: the second.
    assert_eq!(pick_special(&specials, &[90, 0], 0, 5.0), Some(1));
    // Within the gap after the last special: none.
    assert_eq!(pick_special(&specials, &[], 30, 5.0), None);
    // Only the eruption's band reaches 9 m.
    assert_eq!(pick_special(&specials, &[], 0, 9.0), Some(0));
    assert_eq!(pick_special(&specials, &[0, 0], 0, 1.0), None);
}

#[test]
fn a_cooled_down_first_special_lets_the_second_run_on_every_machine() {
    let mut app = burrower_app(with_specials(vec![eruption(), resonance()]));
    tick(&mut app);
    ok(&mut app, "monsters.special_cooldown den 0 30");
    assert!(run_command_line(app.world_mut(), "monsters.special_cooldown den 2 1").is_err());
    named_player(&mut app, "ada", Vec3::new(505.0, 0.9, 0.0));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den special");
    ok(&mut app, "assert.monster_special den 1");
}

#[test]
fn invalid_shapes_are_reported() {
    let mut box_on_feet = slam();
    box_on_feet.aim = MonsterSpecialAim::Feet;
    let mut wide_rim = slam();
    wide_rim.telegraph.rim = 5.0;
    let mut late = eruption();
    late.stagger_seconds = 1.0;
    for (bad, words) in [(box_on_feet, "Box"), (wide_rim, "rim"), (late, "recover")] {
        let problems = MonstersConfig {
            kinds: vec![with_specials(vec![bad])],
            ..Default::default()
        }
        .problems()
        .join("\n");
        assert!(problems.contains(words), "`{words}` in: {problems}");
    }
}
