//! The layered character: which clips play on which layer, from shared state only.

use super::{app, ok, player};
use bevy::prelude::*;
use retreat_engine_api::*;
use retreat_gameplay_api::*;
use retreat_module_character_visuals::*;

fn info(name: &str, duration: f32, looping: bool, speed: f32) -> ClipInfo {
    ClipInfo {
        name: name.to_string(),
        duration,
        looping,
        speed,
        hit_time: 0.0,
    }
}

fn gait(prefix: &str, speed: f32) -> DirectionalGait {
    DirectionalGait {
        forward: prefix.to_string(),
        back: format!("{prefix}_back"),
        left: format!("{prefix}_strafe_left"),
        right: format!("{prefix}_strafe_right"),
        speed,
    }
}

fn weapon(stance: &str, attacks: &[&str]) -> WeaponClips {
    WeaponClips {
        stance: stance.to_string(),
        attacks: attacks.iter().map(|attack| attack.to_string()).collect(),
    }
}

/// The crawler's clip names with round numbers.
pub(crate) fn animations() -> LayeredAnimations {
    let mut clips = vec![
        info("idle", 3.0, true, 0.0),
        info("walk", 1.0, true, 1.5),
        info("sprint", 0.6, true, 9.0),
    ];
    for (prefix, duration, speed) in [("jog", 0.8, 3.0), ("run", 0.6, 6.0)] {
        for suffix in ["", "_back", "_strafe_left", "_strafe_right"] {
            clips.push(info(&format!("{prefix}{suffix}"), duration, true, speed));
        }
    }
    for stance in [
        "unarmed_idle",
        "sword_shield_idle",
        "greatsword_idle",
        "bow_idle",
        "staff_idle",
        "block_hold",
        "jump_air",
    ] {
        clips.push(info(stance, 2.0, true, 0.0));
    }
    for (name, duration) in [
        ("unarmed_punch", 0.6),
        ("sword_slash", 0.5),
        ("greatsword_slash", 1.0),
        ("bow_shot", 0.7),
        ("staff_bolt", 0.8),
        ("block_raise", 0.2),
        ("jump_start", 0.2),
        ("jump_land", 0.4),
        ("dodge_forward", 0.5),
        ("dodge_back", 0.5),
        ("dodge_left", 0.5),
        ("dodge_right", 0.5),
        ("hit_flinch", 0.3),
        ("death", 1.4),
        ("cast", 0.8),
        ("buff", 1.0),
    ] {
        clips.push(info(name, duration, false, 0.0));
    }
    // The sword's second combo step: 0.5 s, its hit at 0.15 s.
    clips.push(ClipInfo {
        hit_time: 0.15,
        ..info("sword_combo_2", 0.5, false, 0.0)
    });
    let mask = |name: &str, joints: &[&str]| BoneMask {
        name: name.to_string(),
        joints: joints.iter().map(|joint| joint.to_string()).collect(),
    };
    LayeredAnimations {
        clips_file: "models/anims.glb".to_string(),
        clips,
        masks: vec![
            mask("arms", &["upper_arm_l"]),
            mask("upper", &["spine_01", "upper_arm_l"]),
        ],
        arms_mask: "arms".to_string(),
        upper_mask: "upper".to_string(),
        idle: "idle".to_string(),
        walk: "walk".to_string(),
        walk_speed: 1.5,
        jog: gait("jog", 3.0),
        run: gait("run", 6.0),
        sprint: "sprint".to_string(),
        sprint_speed: 9.0,
        walk_from: 0.5,
        jog_from: 2.2,
        run_from: 4.5,
        sprint_from: 7.5,
        bare_hands: weapon("unarmed_idle", &["unarmed_punch"]),
        one_handed: weapon("sword_shield_idle", &["sword_slash", "sword_combo_2"]),
        two_handed: weapon("greatsword_idle", &["greatsword_slash"]),
        bow: weapon("bow_idle", &["bow_shot"]),
        staff: weapon("staff_idle", &["staff_bolt"]),
        block_raise: "block_raise".to_string(),
        block_hold: "block_hold".to_string(),
        jump_start: "jump_start".to_string(),
        jump_air: "jump_air".to_string(),
        jump_land: "jump_land".to_string(),
        dodge: FourWays {
            forward: "dodge_forward".to_string(),
            back: "dodge_back".to_string(),
            left: "dodge_left".to_string(),
            right: "dodge_right".to_string(),
        },
        hit: "hit_flinch".to_string(),
        death: "death".to_string(),
        cast: "cast".to_string(),
        buff: "buff".to_string(),
        crossfade_seconds: 0.15,
        bare_hands_guard_seconds: 4.0,
    }
}

const FRAME: f32 = 1.0 / 64.0;

/// Facing -Z (yaw 0): forward is -Z, right is +X.
fn moving(x: f32, z: f32) -> AnimatorInput {
    AnimatorInput {
        velocity: Vec3::new(x, 0.0, z),
        facing: 0.0,
        grounded: true,
        health: Some(100),
        ..default()
    }
}

fn run_frames(animator: &mut Animator, input: &AnimatorInput, frames: usize) {
    for _ in 0..frames {
        animator.step(&animations(), input, FRAME);
    }
}

fn clips_on(animator: &Animator, layer: AnimationLayer) -> Vec<(String, f32)> {
    animator
        .playing(layer)
        .iter()
        .map(|entry| (entry.clip.clone(), entry.weight))
        .collect()
}

fn only(animator: &Animator, layer: AnimationLayer) -> String {
    let clips = clips_on(animator, layer);
    let full: Vec<&(String, f32)> = clips.iter().filter(|(_, w)| *w >= 0.999).collect();
    assert_eq!(full.len(), 1, "{layer:?}: {clips:?}");
    full[0].0.clone()
}

#[test]
fn speed_and_direction_pick_the_gait_and_its_rate() {
    let animations = animations();
    let forward = Vec2::new(0.0, 1.0);
    assert_eq!(gait_for(&animations, 0.3, forward), None);
    let walk = gait_for(&animations, 1.5, forward).unwrap();
    assert_eq!(walk.clips, vec![("walk".to_string(), 1.0)]);
    assert!((walk.rate - 1.0).abs() < 1e-6);
    let jog = gait_for(&animations, 2.4, forward).unwrap();
    assert_eq!(jog.clips, vec![("jog".to_string(), 1.0)]);
    assert!(
        (jog.rate - 0.8).abs() < 1e-6,
        "rate = speed / authored speed"
    );
    let run = gait_for(&animations, 6.0, Vec2::new(-1.0, 0.0)).unwrap();
    assert_eq!(run.clips, vec![("run_strafe_left".to_string(), 1.0)]);
    let back = gait_for(&animations, 6.0, Vec2::new(0.0, -1.0)).unwrap();
    assert_eq!(back.clips, vec![("run_back".to_string(), 1.0)]);
    let sprint = gait_for(&animations, 9.0, forward).unwrap();
    assert_eq!(sprint.clips, vec![("sprint".to_string(), 1.0)]);
    // Walking or sprinting another way uses the jog and run directions.
    let slow_back = gait_for(&animations, 1.5, Vec2::new(0.0, -1.0)).unwrap();
    assert_eq!(slow_back.clips, vec![("jog_back".to_string(), 1.0)]);
    assert!((slow_back.rate - 0.5).abs() < 1e-6);
    let fast_side = gait_for(&animations, 9.0, Vec2::new(1.0, 0.0)).unwrap();
    assert_eq!(fast_side.clips, vec![("run_strafe_right".to_string(), 1.0)]);
    // A diagonal blends its two directions.
    let diagonal = gait_for(&animations, 6.0, Vec2::new(1.0, 1.0)).unwrap();
    assert_eq!(diagonal.clips.len(), 2, "{:?}", diagonal.clips);
}

#[test]
fn a_new_gait_fades_in_over_the_crossfade_in_phase() {
    let mut animator = Animator::default();
    run_frames(&mut animator, &moving(0.0, -6.0), 64);
    assert_eq!(only(&animator, AnimationLayer::Base), "run");
    // Slowing to a jog: after 4 frames (of a 0.15 s crossfade) both show.
    run_frames(&mut animator, &moving(0.0, -3.0), 4);
    let clips = clips_on(&animator, AnimationLayer::Base);
    assert_eq!(clips.len(), 2, "{clips:?}");
    let jog = clips.iter().find(|(clip, _)| clip == "jog").unwrap().1;
    assert!(jog > 0.2 && jog < 0.6, "{jog}");
    // In phase: both clips at the same fraction of their cycle.
    let entries = animator.playing(AnimationLayer::Base);
    let run = entries.iter().find(|e| e.clip == "run").unwrap();
    let jog = entries.iter().find(|e| e.clip == "jog").unwrap();
    assert!((run.time / 0.6 - jog.time / 0.8).abs() < 1e-4);
    run_frames(&mut animator, &moving(0.0, -3.0), 16);
    assert_eq!(only(&animator, AnimationLayer::Base), "jog");
    assert_eq!(
        clips_on(&animator, AnimationLayer::Base).len(),
        1,
        "run left"
    );
}

#[test]
fn an_attack_plays_on_the_upper_body_at_the_weapons_rate_over_locomotion() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, -3.0);
    input.shown.main_hand = Some(WeaponStyle::TwoHanded);
    run_frames(&mut animator, &input, 32);
    assert_eq!(only(&animator, AnimationLayer::Arms), "greatsword_idle");
    assert_eq!(clips_on(&animator, AnimationLayer::Upper), vec![]);
    // A war axe: 0.9 s, the greatsword slash is 1 s, so it plays at 1/0.9.
    input.shown.count_attack(Some(WeaponStyle::TwoHanded), 0.9);
    run_frames(&mut animator, &input, 16);
    assert_eq!(only(&animator, AnimationLayer::Upper), "greatsword_slash");
    assert_eq!(only(&animator, AnimationLayer::Base), "jog");
    let slash = animator.upper_action.as_ref().unwrap();
    assert!((slash.rate - 1.0 / 0.9).abs() < 1e-4);
    // It starts at 0 in the frame the count rose, then runs 15 frames.
    assert!(
        (slash.time - 15.0 * FRAME / 0.9).abs() < 1e-4,
        "{}",
        slash.time
    );
    // It ends after its 0.9 s and fades out.
    run_frames(&mut animator, &input, 64);
    assert_eq!(clips_on(&animator, AnimationLayer::Upper), vec![]);
    // Every clip the engine gets is listed once, with its mask.
    let playback = animator.playback(&animations());
    let stance = playback
        .iter()
        .find(|c| c.clip == "greatsword_idle")
        .unwrap();
    assert_eq!(stance.mask.as_deref(), Some("arms"));
    assert!(stance.time.is_some());
}

#[test]
fn a_combo_step_plays_its_own_clip_fast_to_the_hit_then_slowly_through_the_recovery() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, 0.0);
    input.shown.main_hand = Some(WeaponStyle::OneHanded);
    run_frames(&mut animator, &input, 8);
    // Step 2 (index 1): wind-up 0.075 s, longest recovery 0.7 s.
    input
        .shown
        .count_combo_attack(Some(WeaponStyle::OneHanded), 1, 0.075, 0.7);
    run_frames(&mut animator, &input, 1);
    let step = animator.upper_action.clone().unwrap();
    assert_eq!(step.clip, "sword_combo_2", "each step has its own clip");
    assert!(
        (step.rate - 0.15 / 0.075).abs() < 1e-4,
        "to the hit: {}",
        step.rate
    );
    // After the wind-up the clip is past its hit and runs at (0.5 - 0.15) / 0.7.
    run_frames(&mut animator, &input, 8);
    let step = animator.upper_action.clone().unwrap();
    assert!(
        (step.rate - 0.35 / 0.7).abs() < 1e-4,
        "after: {}",
        step.rate
    );
    // It starts at 0 in the frame the count rose, then runs 8 frames.
    let expected = 0.15 + (8.0 * FRAME - 0.075) * 0.5;
    assert!(
        (step.time - expected).abs() < 1e-4,
        "{} vs {expected}",
        step.time
    );
    // The steps wrap around past the list: step 3 is the opening clip again.
    input
        .shown
        .count_combo_attack(Some(WeaponStyle::OneHanded), 2, 0.075, 0.7);
    run_frames(&mut animator, &input, 1);
    assert_eq!(animator.upper_action.as_ref().unwrap().clip, "sword_slash");
}

#[test]
fn a_clip_split_moves_on_exactly_across_the_hit() {
    let clip = ClipInfo {
        hit_time: 0.2,
        ..info("swing", 0.6, false, 0.0)
    };
    let mut action = combo_attack_action(&clip, 0.1, 0.8).unwrap();
    action.advance(0.05);
    assert!((action.time - 0.1).abs() < 1e-6);
    action.advance(0.1);
    // 0.05 s to the hit at rate 2, then 0.05 s at rate 0.5.
    assert!((action.time - 0.225).abs() < 1e-6, "{}", action.time);
    assert!(combo_attack_action(&info("swing", 0.6, false, 0.0), 0.1, 0.8).is_none());
}

#[test]
fn bare_hands_raise_their_fists_only_after_a_punch_or_a_hit() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, 0.0);
    run_frames(&mut animator, &input, 8);
    assert_eq!(only(&animator, AnimationLayer::Base), "idle");
    assert_eq!(clips_on(&animator, AnimationLayer::Arms), vec![]);
    input.shown.count_attack(None, 0.6);
    run_frames(&mut animator, &input, 16);
    assert_eq!(only(&animator, AnimationLayer::Upper), "unarmed_punch");
    assert_eq!(only(&animator, AnimationLayer::Arms), "unarmed_idle");
    // Four seconds later the fists come down.
    run_frames(&mut animator, &input, 4 * 64 + 16);
    assert_eq!(clips_on(&animator, AnimationLayer::Arms), vec![]);
    input.health = Some(90);
    run_frames(&mut animator, &input, 4);
    assert!(
        clips_on(&animator, AnimationLayer::Upper)
            .iter()
            .any(|(c, _)| c == "hit_flinch")
    );
}

#[test]
fn a_hit_cuts_an_attack_short_and_flinches() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, 0.0);
    input.shown.main_hand = Some(WeaponStyle::OneHanded);
    run_frames(&mut animator, &input, 8);
    input.shown.count_attack(Some(WeaponStyle::OneHanded), 0.55);
    run_frames(&mut animator, &input, 4);
    input.health = Some(90);
    run_frames(&mut animator, &input, 1);
    assert_eq!(animator.upper_action.as_ref().unwrap().clip, "hit_flinch");
    // An attack and a hit seen in the same frame: the flinch.
    input.shown.count_attack(Some(WeaponStyle::OneHanded), 0.55);
    input.health = Some(80);
    run_frames(&mut animator, &input, 1);
    assert_eq!(animator.upper_action.as_ref().unwrap().clip, "hit_flinch");
}

#[test]
fn dodges_jumps_and_death_take_the_whole_body() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, -6.0);
    input.shown.main_hand = Some(WeaponStyle::OneHanded);
    run_frames(&mut animator, &input, 16);
    input.shown.dodges = 1;
    input.shown.dodge_direction = Vec2::new(-1.0, 0.0);
    run_frames(&mut animator, &input, 12);
    assert_eq!(only(&animator, AnimationLayer::Base), "dodge_left");
    assert_eq!(
        clips_on(&animator, AnimationLayer::Arms),
        vec![],
        "no stance in a dodge"
    );
    run_frames(&mut animator, &input, 32);
    assert_eq!(only(&animator, AnimationLayer::Base), "run");
    // Up into the air, then down.
    let mut air = input;
    air.grounded = false;
    air.velocity.y = 5.0;
    run_frames(&mut animator, &air, 2);
    assert_eq!(animator.base_action.as_ref().unwrap().clip, "jump_start");
    run_frames(&mut animator, &air, 32);
    assert_eq!(only(&animator, AnimationLayer::Base), "jump_air");
    let mut still = moving(0.0, 0.0);
    still.shown = input.shown;
    run_frames(&mut animator, &still, 2);
    assert_eq!(animator.base_action.as_ref().unwrap().clip, "jump_land");
    // Death holds its last frame, the layers above fade away.
    still.health = Some(0);
    run_frames(&mut animator, &still, 3 * 64);
    assert_eq!(only(&animator, AnimationLayer::Base), "death");
    assert_eq!(clips_on(&animator, AnimationLayer::Arms), vec![]);
    let death = animator.playing(AnimationLayer::Base)[0].time;
    assert!(
        (death - 3.0).abs() < 0.1,
        "the clock runs; the engine holds the end: {death}"
    );
    still.health = Some(100);
    run_frames(&mut animator, &still, 32);
    assert_eq!(only(&animator, AnimationLayer::Base), "idle");
}

#[test]
fn the_guard_raises_then_holds_and_casts_and_buffs_play_on_the_upper_body() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, 0.0);
    input.shown.main_hand = Some(WeaponStyle::OneHanded);
    input.shown.shield = true;
    input.guard_raised = true;
    run_frames(&mut animator, &input, 6);
    assert!(
        clips_on(&animator, AnimationLayer::Upper)
            .iter()
            .any(|(c, _)| c == "block_raise")
    );
    run_frames(&mut animator, &input, 32);
    assert_eq!(only(&animator, AnimationLayer::Upper), "block_hold");
    input.guard_raised = false;
    input.shown.abilities = 1;
    input.shown.ability = AbilityLook::Buff;
    run_frames(&mut animator, &input, 16);
    assert_eq!(only(&animator, AnimationLayer::Upper), "buff");
    input.shown.abilities = 2;
    input.shown.ability = AbilityLook::Cast;
    run_frames(&mut animator, &input, 16);
    assert_eq!(only(&animator, AnimationLayer::Upper), "cast");
}

#[test]
fn a_frozen_animator_keeps_its_pose_and_a_posed_one_shows_one_clip() {
    let mut animator = Animator::default();
    run_frames(&mut animator, &moving(0.0, -6.0), 10);
    animator.frozen = true;
    let before = animator.playback(&animations());
    run_frames(&mut animator, &moving(0.0, -6.0), 10);
    assert_eq!(animator.playback(&animations()), before);
    animator.posed = Some(("death".to_string(), 1.4));
    let posed = animator.playback(&animations());
    assert_eq!(posed.len(), 1);
    assert_eq!(
        (posed[0].clip.as_str(), posed[0].time),
        ("death", Some(1.4))
    );
    assert_eq!(posed[0].mask, None);
}

#[test]
fn a_layered_config_names_only_clips_it_has() {
    let mut broken = animations();
    broken.sprint = "dash".to_string();
    let error = broken.validate().unwrap_err();
    assert!(error.contains("sprint: clip `dash`"), "{error}");
    let mut masks = animations();
    masks.upper_mask = "torso".to_string();
    assert!(masks.validate().unwrap_err().contains("mask `torso`"));
}

#[test]
fn a_layered_player_faces_its_look_plays_from_the_clip_file_and_is_not_hidden_dead() {
    let mut app = app(CharacterVisualsConfig {
        layered: Some(LayeredModel {
            path: "models/body.glb".to_string(),
            scale: 1.0,
            yaw: std::f32::consts::PI,
            animations: animations(),
        }),
        ..default()
    });
    let entity = player(&mut app, 0, Vec3::new(3.0, 0.0, 0.0), true);
    app.world_mut().entity_mut(entity).insert(LookAngles {
        yaw: 0.5,
        pitch: 0.0,
    });
    app.update();
    app.update();
    let visual = app.world().get::<CharacterVisual>(entity).unwrap().clone();
    assert_eq!(visual.model.as_deref(), Some("models/body.glb"));
    assert_eq!(
        visual.animation.clips_from.as_deref(),
        Some("models/anims.glb")
    );
    assert_eq!(visual.animation.masks.len(), 2);
    assert!((visual.yaw - (0.5 + std::f32::consts::PI)).abs() < 1e-5);
    // Moving to its right at 3 m/s: the jog's right strafe.
    ok(&mut app, "assert.visuals_clip 0 base jog_strafe_right");
    ok(&mut app, "assert.visuals_clip 0 upper nothing");
    let mut health = Health::full(10);
    health.apply_damage(10);
    app.world_mut().entity_mut(entity).insert(health);
    app.update();
    app.update();
    ok(&mut app, "assert.visuals_hidden 0 false");
    ok(&mut app, "assert.visuals_clip 0 base death");
    ok(&mut app, "visuals.pose 0 sword_slash 0.2");
    app.update();
    let visual = app.world().get::<CharacterVisual>(entity).unwrap();
    assert_eq!(visual.clips.len(), 1);
    assert_eq!(visual.clips[0].clip, "sword_slash");
    let error = run_command_line(app.world_mut(), "visuals.pose 0 fly 1").unwrap_err();
    assert!(
        error.to_string().contains("there is no clip `fly`"),
        "{error}"
    );
}

/// 2026-12-08: what a player wears (`ShownEquipment`) is drawn on its model as the engine's
/// `CharacterOutfit`, and taking the items off empties it.
#[test]
fn a_player_wears_its_shown_equipment() {
    let mut app = app(CharacterVisualsConfig {
        layered: Some(LayeredModel {
            path: "models/body.glb".to_string(),
            scale: 1.0,
            yaw: std::f32::consts::PI,
            animations: animations(),
        }),
        item_looks: vec![
            ItemLook {
                base: "sword".to_string(),
                model: "items/sword.glb".to_string(),
                mount: AttachmentMount::Joint("socket_hand_r".to_string()),
                hides: Vec::new(),
            },
            ItemLook {
                base: "shirt".to_string(),
                model: "items/shirt.glb".to_string(),
                mount: AttachmentMount::Skinned,
                hides: vec!["body_torso".to_string()],
            },
        ],
        ..default()
    });
    let entity = player(&mut app, 0, Vec3::ZERO, true);
    app.world_mut().entity_mut(entity).insert(ShownEquipment {
        worn: vec![
            (EquipSlot::Chest, "shirt".to_string()),
            (EquipSlot::MainHand, "sword".to_string()),
        ],
    });
    app.update();
    let outfit = app.world().get::<CharacterOutfit>(entity).unwrap().clone();
    assert_eq!(outfit.attachments.len(), 2);
    assert_eq!(outfit.attachments[1].model, "items/sword.glb");
    assert_eq!(outfit.hidden_parts, ["body_torso"]);
    app.world_mut()
        .entity_mut(entity)
        .insert(ShownEquipment::default());
    app.update();
    assert_eq!(
        app.world().get::<CharacterOutfit>(entity),
        Some(&CharacterOutfit::default())
    );
}

#[test]
fn item_looks_need_a_layered_model_and_each_base_once() {
    let sword = ItemLook {
        base: "sword".to_string(),
        model: "items/sword.glb".to_string(),
        mount: AttachmentMount::Skinned,
        hides: Vec::new(),
    };
    let without_body = CharacterVisualsConfig {
        item_looks: vec![sword.clone()],
        ..default()
    };
    assert!(without_body.validate().unwrap_err().contains("layered"));
    let twice = CharacterVisualsConfig {
        layered: Some(LayeredModel {
            path: "models/body.glb".to_string(),
            scale: 1.0,
            yaw: 0.0,
            animations: animations(),
        }),
        item_looks: vec![sword.clone(), sword],
        ..default()
    };
    assert!(twice.validate().unwrap_err().contains("`sword` twice"));
}

/// The hit reaction (the user's rule, 2026-12-09): a hit cancels every other clip (a dodge on the
/// base, an attack on the upper body) and nothing new starts until the flinch has played out.
#[test]
fn a_hit_cancels_a_dodge_and_nothing_starts_over_the_flinch() {
    let mut animator = Animator::default();
    let mut input = moving(0.0, 0.0);
    input.shown.main_hand = Some(WeaponStyle::OneHanded);
    run_frames(&mut animator, &input, 8);
    input.shown.dodges = 1;
    run_frames(&mut animator, &input, 2);
    assert_eq!(animator.base_action.as_ref().unwrap().clip, "dodge_forward");
    input.health = Some(90);
    run_frames(&mut animator, &input, 1);
    assert_eq!(animator.base_action, None, "the dodge is cancelled");
    assert_eq!(animator.upper_action.as_ref().unwrap().clip, "hit_flinch");
    // An attack, a cast and a dodge counted during the flinch start nothing.
    input.shown.count_attack(Some(WeaponStyle::OneHanded), 0.55);
    input.shown.abilities += 1;
    input.shown.dodges += 1;
    run_frames(&mut animator, &input, 4);
    assert_eq!(animator.base_action, None);
    assert_eq!(animator.upper_action.as_ref().unwrap().clip, "hit_flinch");
    assert_eq!(only(&animator, AnimationLayer::Base), "idle");
    // The flinch (0.3 s) over: an attack plays again.
    run_frames(&mut animator, &input, 20);
    assert_eq!(animator.upper_action, None);
    input.shown.count_attack(Some(WeaponStyle::OneHanded), 0.55);
    run_frames(&mut animator, &input, 1);
    assert_eq!(animator.upper_action.as_ref().unwrap().clip, "sword_slash");
}
