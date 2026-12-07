//! A kind's special on a marked spot (the Ironclaw Mole's Burrowing Ambush in little): a player in
//! its band starts it, the player's feet are marked and stay marked when the player moves, the
//! monster turns intangible and is moved to the mark while hidden, the hit lands on the mark exactly
//! at its hit time (not one tick before), then it recovers and waits its cooldown; the cracked
//! telegraph shows from the start to the hit; a basic swipe commits its aim; a Cave-In marks
//! several players, hits each spot's players once, and a side-step dodges it; a wall between an
//! extra spot and a player inside its circle shields the player.

use bevy::prelude::*;
use retreat_engine_api::{
    BoxVisual, CastHit, DiscVisual, Intangible, PhysicsCaster, PhysicsTeleport, RayCast, ShapeCast,
    run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_monsters::*;

use super::{apply_hits, find, kind, ok, player, tick, ticks};

fn telegraph() -> MonsterMarkTelegraph {
    MonsterMarkTelegraph {
        color: [0.45, 0.32, 0.2],
        opacity: 0.3,
        rim: 0.12,
        cracks: 5,
        crack_color: [1.0, 0.45, 0.12],
        crack_glow: 1.5,
        crack_width: 0.06,
        rockfall: None,
        crystals: None,
    }
}

/// A burrower: swipes within 1.5 m; from 3 to 10 m it burrows (2 s to the hit, hidden and moved at
/// 1.3 s, solid again at 1.8 s), hits 1.8 m round the mark for 14, recovers 1.2 s, waits 8 to 14 s.
pub(crate) fn burrower() -> MonsterKind {
    MonsterKind {
        id: "rat".to_string(),
        notice_radius: 12.0,
        specials: vec![MonsterSpecial {
            damage: 14,
            min_range: 3.0,
            max_range: 10.0,
            hit_seconds: 2.0,
            recover_seconds: 1.2,
            cooldown_seconds: [8.0, 14.0],
            radius: 1.8,
            telegraph: telegraph(),
            relocate: Some(MonsterRelocate {
                move_at: 1.3,
                intangible_from: 1.3,
                intangible_until: 1.8,
            }),
            spots: None,
            aim: MonsterSpecialAim::Feet,
            area: MonsterSpecialArea::Circles,
            stagger_seconds: 0.0,
        }],
        ..kind()
    }
}

pub(crate) fn burrower_app(kind: MonsterKind) -> App {
    let mut app = super::app();
    app.insert_resource(MonstersConfig {
        kinds: vec![kind],
        ..Default::default()
    })
    .add_systems(FixedUpdate, apply_hits.in_set(GameplaySystems::Damage));
    app
}

pub(crate) fn hits(app: &App) -> Vec<(Entity, u32)> {
    app.world().resource::<super::Seen>().hits.clone()
}

fn monster(app: &mut App) -> Entity {
    find(app.world_mut(), "monster_den_1").expect("the monster")
}

#[test]
fn a_player_in_its_band_is_marked_and_the_hit_lands_on_the_mark_at_its_hit_time() {
    let mut app = burrower_app(burrower());
    tick(&mut app);
    // 6 m away: inside the 3 to 10 m band.
    let ada = player(&mut app, 506.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den special");
    let mole = monster(&mut app);
    let mark = app
        .world()
        .get::<MonsterMark>(mole)
        .cloned()
        .expect("marked");
    assert_eq!(mark.0.len(), 1, "one mark without spots");
    assert!(
        mark.0[0].distance(Vec3::new(506.0, 0.0, 0.0)) < 1e-4,
        "the player's feet: {mark:?}"
    );
    // The player steps 1 m aside: the mark stays where it was (locked at the start).
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(506.0, 0.9, 1.0));
    // Tick 84 (1.3 s rounded up): it turns intangible and is sent to the mark.
    ticks(&mut app, 83);
    assert!(app.world().get::<Intangible>(mole).is_none());
    assert!(app.world().get::<PhysicsTeleport>(mole).is_none());
    tick(&mut app);
    ok(&mut app, "assert.monster_intangible den yes");
    let teleport = *app.world().get::<PhysicsTeleport>(mole).expect("moved");
    let size = CharacterSize::default();
    assert!(teleport.0.distance(mark.0[0] + Vec3::Y * size.height / 2.0) < 1e-4);
    assert_eq!(
        app.world().get::<MonsterMark>(mole),
        Some(&mark),
        "still locked"
    );
    // The physics is the engine's: put the body where the teleport asked.
    app.world_mut()
        .entity_mut(mole)
        .remove::<PhysicsTeleport>()
        .insert(Transform::from_translation(teleport.0));
    ok(&mut app, "assert.monster_relocated den 84");
    // Tick 116 (1.8 s): solid again before the hit.
    ticks(&mut app, 31);
    ok(&mut app, "assert.monster_intangible den yes");
    tick(&mut app);
    ok(&mut app, "assert.monster_intangible den no");
    // Tick 128 (2.0 s): the hit, not one tick before; the player 1 m from the mark is inside.
    ticks(&mut app, 11);
    assert!(hits(&app).is_empty());
    assert!(run_command_line(app.world_mut(), "assert.monster_release den 128").is_err());
    tick(&mut app);
    assert_eq!(hits(&app), [(ada, 14)]);
    ok(&mut app, "assert.monster_release den 128");
    ok(&mut app, "assert.monster_bite den 128");
    ok(&mut app, "assert.monster_mode den special_recover");
    assert!(
        app.world().get::<MonsterMark>(mole).is_none(),
        "the mark goes at the hit"
    );
    let monster_state = app.world().get::<Monster>(mole).unwrap();
    assert_eq!((monster_state.specials, monster_state.swings), (1, 0));
}

#[test]
fn a_player_who_leaves_the_marked_circle_is_safe() {
    let mut app = burrower_app(burrower());
    tick(&mut app);
    let ada = player(&mut app, 506.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den special");
    // 2.5 m from the mark: beyond its 1.8 m circle.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(506.0, 0.9, 2.5));
    ticks(&mut app, 128);
    ok(&mut app, "assert.monster_release den 128");
    assert!(hits(&app).is_empty(), "{:?}", hits(&app));
}

#[test]
fn it_recovers_then_swipes_in_reach_and_waits_its_cooldown_before_the_next_special() {
    let mut app = burrower_app(burrower());
    tick(&mut app);
    let ada = player(&mut app, 506.0);
    tick(&mut app);
    ticks(&mut app, 128);
    ok(&mut app, "assert.monster_mode den special_recover");
    // Recovery 1.2 s (77 ticks).
    ticks(&mut app, 76);
    ok(&mut app, "assert.monster_mode den special_recover");
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den chase");
    // Still in the band but cooling down: it chases instead of burrowing again.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(506.0, 0.9, 0.0));
    ticks(&mut app, 5);
    assert!(run_command_line(app.world_mut(), "assert.monster_mode den special").is_err());
    // In reach of its swipe it swings as any monster.
    let mole = monster(&mut app);
    let at = app.world().get::<Transform>(mole).unwrap().translation;
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_translation(at + Vec3::X));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den windup");
    // The cooldown (8 to 14 s from the hit) over, it burrows again from its band.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_translation(at + Vec3::X * 6.0));
    let mut again = false;
    for _ in 0..(14 * 64) {
        tick(&mut app);
        if run_command_line(app.world_mut(), "assert.monster_mode den special").is_ok() {
            again = true;
            break;
        }
    }
    assert!(again, "it burrows again once cooled down");
}

#[test]
fn the_cracked_telegraph_shows_on_the_mark_from_the_start_to_the_hit() {
    let mut app = burrower_app(burrower());
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    player(&mut app, 506.0);
    ok(&mut app, "assert.monster_mark den gone");
    tick(&mut app);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_mark den shown");
    let circle = find(app.world_mut(), "monster_den_1/mark_0_circle").expect("circle");
    let disc = *app.world().get::<DiscVisual>(circle).unwrap();
    assert_eq!((disc.radius, disc.inner_radius), (1.8, 0.0));
    let at = app.world().get::<Transform>(circle).unwrap().translation;
    assert!(
        at.distance(Vec3::new(506.0, 0.03, 0.0)) < 1e-3,
        "on the mark: {at}"
    );
    let crack = find(app.world_mut(), "monster_den_1/mark_0_crack_0").expect("a crack");
    assert!(app.world().get::<BoxVisual>(crack).is_some());
    assert!(
        find(app.world_mut(), "monster_den_1/mark_0_crack_14").is_some(),
        "5 cracks of 3"
    );
    ticks(&mut app, 128);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_mark den gone");
}

#[test]
fn a_committed_swipe_does_not_turn_through_its_wind_up() {
    let mut swiper = kind();
    swiper.attack.commit_aim = true;
    swiper.attack.windup_seconds = 0.8;
    let mut app = burrower_app(swiper);
    tick(&mut app);
    let ada = player(&mut app, 501.0);
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den windup");
    let mole = monster(&mut app);
    let yaw = app.world().get::<LookAngles>(mole).unwrap().yaw;
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(500.0, 0.9, 1.0));
    ticks(&mut app, 10);
    assert_eq!(app.world().get::<LookAngles>(mole).unwrap().yaw, yaw);
}

/// A Cave-In: from 3 to 10 m it marks up to two players and two extra spots on each one's line, 1.2 m
/// circles 2 m apart; rocks fall from 1.3 s; the hit at 2.0 s.
fn caver() -> MonsterKind {
    let mut kind = burrower();
    let mut special = kind.specials[0];
    special.relocate = None;
    special.radius = 1.2;
    special.spots = Some(MonsterSpecialSpots {
        max_marked: 2,
        extra_per_mark: 2,
        spacing: 2.0,
    });
    special.telegraph.rockfall = Some(MonsterRockfall {
        from_seconds: 1.65,
        height: 6.0,
        rocks: 2,
        size: 0.9,
        color: [0.4, 0.35, 0.3],
        rest_seconds: 0.4,
        dust_seconds: 0.5,
        dust_color: [0.5, 0.45, 0.4],
        dust_opacity: 0.6,
    });
    kind.specials = vec![special];
    kind
}

pub(crate) fn named_player(app: &mut App, name: &str, at: Vec3) -> Entity {
    app.world_mut()
        .spawn((
            Name::new(name.to_string()),
            PlayerId(0),
            Transform::from_translation(at),
            Health::full(100),
            CombatFaction::Player,
        ))
        .id()
}

#[test]
fn a_cave_in_marks_the_players_in_range_hits_every_spot_once_and_a_side_step_dodges_it() {
    let mut app = burrower_app(caver());
    tick(&mut app);
    // Bea is nearest (5 m: the target), Ada 6 m, Cal 7 m (beyond the two marked).
    let bea = named_player(&mut app, "bea", Vec3::new(504.0, 0.9, 3.0));
    let ada = named_player(&mut app, "ada", Vec3::new(506.0, 0.9, 0.0));
    let cal = named_player(&mut app, "cal", Vec3::new(507.0, 0.9, 0.0));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den special");
    let caver = monster(&mut app);
    let marks = app
        .world()
        .get::<MonsterMark>(caver)
        .cloned()
        .expect("marked");
    assert_eq!(marks.0.len(), 2, "the two nearest: {marks:?}");
    assert!(
        marks.0[0].distance(Vec3::new(504.0, 0.0, 3.0)) < 1e-4,
        "the target first"
    );
    assert!(marks.0[1].distance(Vec3::new(506.0, 0.0, 0.0)) < 1e-4);
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_marks den 6");
    ok(&mut app, "assert.monster_rocks den 0");
    // Bea steps 1.5 m to the side of her line (from the monster through her): out of all spots.
    let side = Vec3::new(-0.6, 0.0, 0.8) * 1.5;
    app.world_mut()
        .entity_mut(bea)
        .insert(Transform::from_translation(
            Vec3::new(504.0, 0.9, 3.0) + side,
        ));
    ticks(&mut app, 127);
    assert!(hits(&app).is_empty(), "not one tick before");
    tick(&mut app);
    ok(&mut app, "assert.monster_release den 128");
    // Ada stands on her mark; Cal on two overlapping spots (Ada's and its extra beyond): once.
    let mut landed = hits(&app);
    landed.sort();
    let mut expected = vec![(ada, 14), (cal, 14)];
    expected.sort();
    assert_eq!(landed, expected, "bea {bea:?}");
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_marks den 0");
    ok(&mut app, "assert.monster_mark den gone");
}

#[test]
fn invalid_special_data_is_reported() {
    let mut bad = burrower();
    let mut special = bad.specials[0];
    special.min_range = 1.0;
    special.cooldown_seconds = [9.0, 8.0];
    special.relocate = Some(MonsterRelocate {
        move_at: 1.0,
        intangible_from: 1.3,
        intangible_until: 2.5,
    });
    bad.specials = vec![special];
    let problems = MonstersConfig {
        kinds: vec![bad],
        ..Default::default()
    }
    .problems()
    .join("\n");
    for expected in [
        "special.min_range 1 is inside the basic attack's reach 1.5",
        "special.cooldown_seconds",
        "special.relocate needs",
    ] {
        assert!(problems.contains(expected), "{expected}: {problems}");
    }
}

/// A `rock` body stands in every ray that starts beyond x 507.5 (the extra spot beyond the mark at
/// 508): a wall between that spot and anyone near it.
fn rock_beyond_ray(world: &mut World, ray: &RayCast) -> Option<CastHit> {
    if ray.origin.x < 507.5 {
        return None;
    }
    let entity = find(world, "rock")?;
    Some(CastHit {
        entity,
        name: "rock".to_string(),
        distance: 0.3,
        point: ray.origin,
        normal: Vec3::X,
    })
}

pub(crate) fn no_shape(_: &mut World, _: &ShapeCast) -> Option<CastHit> {
    None
}

/// Ada is marked at 506 (extras at 504 and 508); she steps to 507.6, out of her own circle (1.6 m)
/// and inside the extra spot's at 508 (0.4 m). Without a wall it hits her; with a rock between that
/// spot and her it does not (the area burst's wall rule).
fn cave_in_on_an_extra_spot(wall: bool) -> Vec<(Entity, u32)> {
    let mut app = burrower_app(caver());
    if wall {
        app.insert_resource(PhysicsCaster {
            ray: rock_beyond_ray,
            shape: no_shape,
        });
        app.world_mut()
            .spawn((Name::new("rock"), Transform::from_xyz(508.0, 0.9, 0.0)));
    }
    tick(&mut app);
    let ada = named_player(&mut app, "ada", Vec3::new(506.0, 0.9, 0.0));
    tick(&mut app);
    ok(&mut app, "assert.monster_mode den special");
    app.world_mut().run_schedule(Update);
    ok(&mut app, "assert.monster_marks den 3");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(507.6, 0.9, 0.0));
    ticks(&mut app, 128);
    ok(&mut app, "assert.monster_release den 128");
    let landed = hits(&app);
    assert!(
        landed.iter().all(|(target, _)| *target == ada),
        "{landed:?}"
    );
    landed
}

#[test]
fn a_cave_in_extra_spot_hits_a_player_in_its_circle_unless_a_wall_stands_between() {
    assert_eq!(
        cave_in_on_an_extra_spot(false).len(),
        1,
        "the extra spot hits"
    );
    assert!(
        cave_in_on_an_extra_spot(true).is_empty(),
        "the rock shields the player from that spot"
    );
}
