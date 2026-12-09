//! Melee with only Bevy and the contract crates. A stand-in caster says a ball meets the rat when
//! it is swept towards it within reach (the engine's real casts are checked by the testbed's
//! scripts).

mod combo;

use bevy::prelude::*;
use retreat_engine_api::{
    CastHit, CommandRegistry, CommandResult, LagCaster, NetCommandSender, RayCast, RetiredEntity,
    ShapeCast, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_melee::*;

fn rat(world: &mut World) -> Option<(Entity, Vec3)> {
    world
        .query_filtered::<(Entity, &Name, &Transform), Without<RetiredEntity>>()
        .iter(world)
        .find(|(_, name, _)| name.as_str() == "rat")
        .map(|(entity, _, transform)| (entity, transform.translation))
}

/// Meets the rat (a ball of radius 0.4) when the sweep points within 10 degrees of it.
fn towards_rat(world: &mut World, cast: &ShapeCast, _view_tick: f64) -> Option<CastHit> {
    let (entity, at) = rat(world)?;
    let to = at - cast.origin;
    let distance = to.length() - 0.4;
    let angle = cast.direction.angle_between(to);
    (distance <= cast.max_distance && angle < 10.0_f32.to_radians()).then(|| CastHit {
        entity,
        name: "rat".to_string(),
        distance,
        point: at,
        normal: Vec3::Y,
    })
}

fn no_ray(_: &mut World, _: &RayCast, _: f64) -> Option<CastHit> {
    None
}

#[derive(Resource, Default)]
struct Hits(Vec<(Entity, u32)>);

fn collect(mut hits: MessageReader<HitRequested>, mut seen: ResMut<Hits>) {
    for hit in hits.read() {
        seen.0.push((hit.target, hit.amount));
    }
}

fn catalog() -> GridItemCatalog {
    GridItemCatalog {
        bases: vec![
            ItemBase {
                id: "shield".to_string(),
                name: "Shield".to_string(),
                size: UVec2::new(2, 2),
                slots: vec![EquipSlot::OffHand],
                max_stack: 1,
                shield: true,
                ..Default::default()
            },
            ItemBase {
                id: "axe".to_string(),
                name: "Axe".to_string(),
                size: UVec2::new(2, 3),
                slots: vec![EquipSlot::MainHand],
                two_handed: true,
                max_stack: 1,
                weapon: Some(WeaponProfile {
                    style: WeaponStyle::TwoHanded,
                    damage: 20,
                    attack_seconds: 1.0,
                    reach: 2.2,
                    cost: 15,
                }),
                ..Default::default()
            },
        ],
        rarities: vec![ItemRarity {
            id: "common".to_string(),
            name: "Common".to_string(),
            weight: 1,
            affixes: (0, 0),
            color: [1.0; 3],
        }],
        affixes: Vec::new(),
    }
}

fn character() -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId("ada-1".to_string()),
        name: "Ada".to_string(),
        account: AccountId("ada".to_string()),
    }
}

fn app() -> (App, Entity) {
    app_with(MeleeConfig::default())
}

fn app_with(config: MeleeConfig) -> (App, Entity) {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .insert_resource(config)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(catalog())
        .insert_resource(LagCaster {
            ray: no_ray,
            shape: towards_rat,
        })
        .init_resource::<Hits>()
        .add_plugins(MeleeModulePlugin)
        .add_systems(FixedUpdate, collect.after(GameplaySystems::Act));
    let ada = app
        .world_mut()
        .spawn((
            Name::new("ada"),
            PlayerId(0),
            character(),
            Transform::from_xyz(0.0, 1.0, 0.0),
            Health::full(100),
            CombatFaction::Player,
            Vitals::full(30, 0),
        ))
        .id();
    app.world_mut().spawn((
        Name::new("rat"),
        Transform::from_xyz(0.0, 1.0, -1.5),
        Health::full(20),
        CombatFaction::Monster,
    ));
    tick(&mut app);
    (app, ada)
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

/// Runs a line as player 0's input, as the server does.
fn send(app: &mut App, line: &str) -> CommandResult {
    app.world_mut().insert_resource(NetCommandSender(Some(0)));
    let result = run_command_line(app.world_mut(), line);
    app.world_mut().insert_resource(NetCommandSender(None));
    tick(app);
    result
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

fn not_ready(app: &mut App) {
    let error = run_command_line(app.world_mut(), "assert.melee_ready ada")
        .expect_err("the weapon should not be ready");
    assert!(error.to_string().contains("chain window"), "{error}");
}

fn hits(app: &App) -> Vec<(Entity, u32)> {
    app.world().resource::<Hits>().0.clone()
}

/// Bare hands' 0.6 s is 39 ticks; a swing not chained recovers twice that (the combo's default
/// `final_recover_percent` 200).
const FISTS_LONG_RECOVERY: u32 = 78;

/// Yaw 0 looks along -Z, where the rat is; yaw pi looks away.
const AT_RAT: &str = "melee.swing 0 0 0";
const AWAY: &str = "melee.swing 3.14159 0 0";

#[test]
fn bare_hands_hit_what_the_swing_touches_and_cost_stamina() {
    let (mut app, ada) = app();
    send(&mut app, AWAY).unwrap();
    assert!(hits(&app).is_empty(), "the rat is behind");
    ok(&mut app, "assert.melee_swings ada 1");
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 25);
    // Without a combo every swing takes the long recovery: 2 x 0.6 s.
    for _ in 0..FISTS_LONG_RECOVERY {
        tick(&mut app);
    }
    send(&mut app, AT_RAT).unwrap();
    let rat = rat(app.world_mut()).unwrap().0;
    assert_eq!(hits(&app), [(rat, 4)], "bare hands: 4 at 100% power");
    // Not ready yet: the swing is ignored (a refusal is normal for a network input).
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 2");
}

#[test]
fn without_stamina_there_is_no_swing() {
    let (mut app, ada) = app();
    app.world_mut().entity_mut(ada).insert(Vitals::full(4, 0));
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 0");
    assert!(hits(&app).is_empty());
}

fn equip(app: &mut App, base: &str, slot: EquipSlot) {
    let equipment = container_id(ContainerKind::Equipment, &character().id);
    if container_entity(app.world_mut(), &equipment).is_none() {
        spawn_container(
            app.world_mut(),
            ItemContainer {
                id: equipment.clone(),
                kind: ContainerKind::Equipment,
                title: "Equipment".to_string(),
                layout: ContainerLayout::Equipment,
                character: character().id,
                only_in_safe_area: false,
                drop_command: "equipment.put".to_string(),
                record_owner: "character/ada-1".to_string(),
                record_part: "equipment".to_string(),
            },
            PlayerId(0),
            None,
        );
    }
    let size = catalog().base(base).unwrap().size;
    spawn_item(
        app.world_mut(),
        PlacedItem {
            item: GridItem {
                uid: ItemUid(slot.index() as u64 + 1),
                base: base.to_string(),
                rarity: "common".to_string(),
                affixes: Vec::new(),
                level_requirement: 1,
                quantity: 1,
                size,
            },
            place: ItemPlace {
                container: equipment,
                x: slot.index(),
                y: 0,
                rotated: false,
            },
        },
        PlayerId(0),
    );
}

#[test]
fn a_two_handed_weapon_hits_harder_scaled_by_power() {
    let (mut app, ada) = app();
    equip(&mut app, "axe", EquipSlot::MainHand);
    app.world_mut().entity_mut(ada).insert(CharacterStats {
        melee_power: 150,
        ..Default::default()
    });
    send(&mut app, AT_RAT).unwrap();
    let rat = rat(app.world_mut()).unwrap().0;
    assert_eq!(hits(&app), [(rat, 30)]);
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 15);
}

#[test]
fn a_shield_raises_the_guard_which_drains_stamina_and_stops_swings() {
    let (mut app, ada) = app();
    send(&mut app, "melee.guard 1").unwrap();
    ok(&mut app, "assert.guard ada down");
    equip(&mut app, "shield", EquipSlot::OffHand);
    send(&mut app, "melee.guard 1").unwrap();
    ok(&mut app, "assert.guard ada up");
    let guard = *app.world().get::<Guard>(ada).unwrap();
    assert_eq!((guard.arc_degrees, guard.stamina_per_block), (120.0, 10));
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 0");
    // 30 stamina at 6 per second: down within six seconds.
    for _ in 0..(64 * 6) {
        tick(&mut app);
    }
    ok(&mut app, "assert.guard ada down");
    send(&mut app, "melee.guard 0").unwrap();
    ok(&mut app, "assert.guard ada down");
}

#[test]
fn a_swing_while_sprinting_stops_the_sprint_and_holds_the_swinger_still() {
    let (mut app, ada) = app();
    app.world_mut().entity_mut(ada).insert(Sprinting(true));
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 1");
    assert!(
        app.world().get::<StopSprint>(ada).is_some(),
        "the sprint is asked to stop"
    );
    let slow = *app.world().get::<AttackSlow>(ada).unwrap();
    // No moving until the step ends: no wind-up (no hit time) plus the long recovery.
    assert_eq!(
        (slow.ticks_left, slow.speed_percent),
        (FISTS_LONG_RECOVERY, 0)
    );
}

#[test]
fn a_swing_says_an_attack_started_which_ends_an_arrival_protection() {
    let (mut app, ada) = app();
    send(&mut app, AT_RAT).unwrap();
    let messages = app.world().resource::<Messages<AttackStarted>>();
    let attackers: Vec<Entity> = messages
        .iter_current_update_messages()
        .map(|attack| attack.attacker)
        .collect();
    assert_eq!(attackers, vec![ada]);
}

/// The swing sound ids asked for since the last call.
fn heard(app: &mut App) -> Vec<String> {
    std::mem::take(
        &mut app
            .world_mut()
            .resource_mut::<retreat_engine_api::SoundEvents>()
            .requests,
    )
    .into_iter()
    .map(|event| event.id)
    .collect()
}

#[test]
fn each_swing_is_heard_once_from_the_swinger() {
    let (mut app, _) = app_with(MeleeConfig {
        swing_sound: Some(SoundCue::new("sounds/swing.wav", 0.5)),
        ..MeleeConfig::default()
    });
    tick(&mut app);
    assert!(heard(&mut app).is_empty());
    send(&mut app, AWAY).unwrap();
    assert_eq!(heard(&mut app), ["swing/ada/1"]);
    for _ in 0..FISTS_LONG_RECOVERY {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a swing is heard once");
    send(&mut app, AWAY).unwrap();
    assert_eq!(heard(&mut app), ["swing/ada/2"]);
}

#[test]
fn swings_are_silent_by_default() {
    let (mut app, _) = app();
    send(&mut app, AWAY).unwrap();
    ok(&mut app, "assert.melee_swings ada 1");
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid MeleeConfig: swing_sound")]
fn a_too_loud_swing_names_its_field() {
    let _ = app_with(MeleeConfig {
        swing_sound: Some(SoundCue::new("sounds/swing.wav", 99.0)),
        ..MeleeConfig::default()
    });
}

/// Bare hands' hit at a third of their 0.6 s: 0.2 s, 13 ticks after the swing starts.
fn with_hit_time(app: &mut App) {
    app.world_mut().insert_resource(AttackTiming {
        bare_hands: 1.0 / 3.0,
        ..default()
    });
}

#[test]
fn a_swing_lands_at_its_hit_time_and_not_before() {
    let (mut app, ada) = app();
    with_hit_time(&mut app);
    send(&mut app, AT_RAT).unwrap();
    // Started: counted, paid, the animation's count risen; nothing hit yet.
    ok(&mut app, "assert.melee_swings ada 1");
    ok(&mut app, "assert.melee_landed ada 0");
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 25);
    assert_eq!(app.world().get::<ShownActions>(ada).unwrap().attacks, 1);
    for _ in 0..12 {
        tick(&mut app);
        assert!(hits(&app).is_empty(), "no hit before the hit time");
    }
    tick(&mut app);
    let rat = rat(app.world_mut()).unwrap().0;
    assert_eq!(hits(&app), [(rat, 4)], "the hit, 13 ticks after the start");
    ok(&mut app, "assert.melee_landed ada 1");
}

#[test]
fn a_swing_whose_swinger_dies_before_the_hit_time_never_lands() {
    let (mut app, ada) = app();
    with_hit_time(&mut app);
    send(&mut app, AT_RAT).unwrap();
    for _ in 0..5 {
        tick(&mut app);
    }
    let mut health = *app.world().get::<Health>(ada).unwrap();
    health.apply_damage(100);
    app.world_mut().entity_mut(ada).insert(health);
    for _ in 0..30 {
        tick(&mut app);
    }
    assert!(hits(&app).is_empty(), "the dead do not land a swing");
    ok(&mut app, "assert.melee_landed ada 0");
    assert_eq!(
        app.world().get::<Vitals>(ada).unwrap().stamina(),
        25,
        "the stamina stays spent"
    );
}

#[test]
fn a_swing_lands_from_where_the_swinger_stands_at_the_hit_time() {
    let (mut app, ada) = app();
    with_hit_time(&mut app);
    // The rat is 1.5 m ahead: in reach at the start, out of reach once Ada stepped back 3 m.
    send(&mut app, AT_RAT).unwrap();
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(0.0, 1.0, 3.0));
    for _ in 0..20 {
        tick(&mut app);
    }
    assert!(
        hits(&app).is_empty(),
        "judged where the swinger is at the hit"
    );
    ok(&mut app, "assert.melee_landed ada 1");
}

#[test]
fn a_swinger_hit_before_the_hit_time_loses_the_swing() {
    let (mut app, ada) = app();
    with_hit_time(&mut app);
    send(&mut app, AT_RAT).unwrap();
    tick(&mut app);
    app.world_mut().write_message(HitApplied {
        target: ada,
        attacker: None,
        amount: 1,
        kind: HitKind::Melee,
        blocked: false,
        remaining: 99,
    });
    for _ in 0..64 {
        tick(&mut app);
    }
    assert!(hits(&app).is_empty(), "the interrupted swing never lands");
    ok(&mut app, "assert.melee_landed ada 0");
}

/// Bare hands chain 4 steps, with the hit at a third of their 0.6 s (13 ticks).
fn combo_app() -> (App, Entity) {
    let (mut app, ada) = app_with(MeleeConfig {
        combo: MeleeCombo {
            bare_hands_steps: 4,
            ..MeleeCombo::default()
        },
        ..MeleeConfig::default()
    });
    with_hit_time(&mut app);
    app.world_mut().entity_mut(ada).insert(Vitals::full(100, 0));
    let rat = rat(app.world_mut()).unwrap().0;
    app.world_mut().entity_mut(rat).insert(Health::full(1000));
    (app, ada)
}

/// Opening wind-up 13 ticks, chained 40% of it (5); short recovery 39 - 13 = 26, long 52; the
/// window 0.2 s (13 ticks) after the chain point.
const OPENING_WINDUP: u32 = 13;
const CHAINED_WINDUP: u32 = 5;
const SHORT_RECOVERY: u32 = 26;
const LONG_RECOVERY: u32 = 52;

fn ticks(app: &mut App, count: u32) {
    for _ in 0..count {
        tick(app);
    }
}

#[test]
fn four_chained_swings_hit_10_10_10_15_in_ratio_and_the_last_recovers_long() {
    let (mut app, ada) = combo_app();
    let rat = rat(app.world_mut()).unwrap().0;
    // Step 1: the command's tick is the first of its wind-up.
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_step ada 1");
    ticks(&mut app, OPENING_WINDUP - 1 + SHORT_RECOVERY);
    for step in 2..=4 {
        ok(&mut app, "assert.melee_ready ada");
        send(&mut app, AT_RAT).unwrap();
        ok(&mut app, &format!("assert.melee_step ada {step}"));
        let slow = *app.world().get::<AttackSlow>(ada).unwrap();
        assert_eq!(slow.speed_percent, 0, "no moving during step {step}");
        ticks(&mut app, CHAINED_WINDUP - 1 + SHORT_RECOVERY);
    }
    ok(&mut app, "assert.melee_swings ada 4");
    ok(&mut app, "assert.melee_landed ada 4");
    assert_eq!(
        hits(&app),
        [(rat, 4), (rat, 4), (rat, 4), (rat, 6)],
        "the finisher deals 150%"
    );
    let shown = *app.world().get::<ShownActions>(ada).unwrap();
    assert_eq!(shown.attack_step, 3, "the animation knows the step");
    // The last step recovers long: still running after the short recovery, never chains.
    ok(&mut app, "assert.melee_step ada 4");
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 4");
    ticks(&mut app, LONG_RECOVERY - SHORT_RECOVERY);
    ok(&mut app, "assert.melee_step ada none");
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_step ada 1");
}

#[test]
fn a_chained_swing_hits_after_the_short_wind_up() {
    let (mut app, _) = combo_app();
    send(&mut app, AT_RAT).unwrap();
    ticks(&mut app, OPENING_WINDUP - 1 + SHORT_RECOVERY);
    let before = hits(&app).len();
    send(&mut app, AT_RAT).unwrap();
    ticks(&mut app, CHAINED_WINDUP - 1);
    assert_eq!(hits(&app).len(), before, "not one tick early");
    tick(&mut app);
    assert_eq!(hits(&app).len(), before + 1, "the chained hit");
}

#[test]
fn a_swing_before_the_chain_point_is_refused_and_one_after_the_window_too() {
    let (mut app, _) = combo_app();
    ok(&mut app, "assert.melee_ready ada");
    send(&mut app, AT_RAT).unwrap();
    ticks(&mut app, OPENING_WINDUP - 1 + SHORT_RECOVERY - 2);
    not_ready(&mut app);
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 1");
    // Past the window: the long recovery runs out and the combo ends.
    ticks(&mut app, 2 + 13 + 1);
    not_ready(&mut app);
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 1");
    ok(&mut app, "assert.melee_step ada 1");
    ticks(&mut app, LONG_RECOVERY);
    ok(&mut app, "assert.melee_step ada none");
    ok(&mut app, "assert.melee_ready ada");
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_step ada 1");
}

#[test]
fn damage_ends_the_combo_and_frees_the_swinger() {
    let (mut app, ada) = combo_app();
    send(&mut app, AT_RAT).unwrap();
    ticks(&mut app, OPENING_WINDUP + 2);
    app.world_mut().write_message(HitApplied {
        target: ada,
        attacker: None,
        amount: 1,
        kind: HitKind::Melee,
        blocked: false,
        remaining: 99,
    });
    tick(&mut app);
    ok(&mut app, "assert.melee_step ada none");
    assert!(app.world().get::<AttackSlow>(ada).is_none(), "free to move");
}

#[test]
fn raising_the_guard_ends_the_combo() {
    let (mut app, ada) = combo_app();
    equip(&mut app, "shield", EquipSlot::OffHand);
    send(&mut app, AT_RAT).unwrap();
    send(&mut app, "melee.guard 1").unwrap();
    ok(&mut app, "assert.melee_step ada none");
    assert!(app.world().get::<AttackSlow>(ada).is_none());
}

/// The hit reaction (the user's rule, 2026-12-09): while the contract's `HitStun` holds, no swing
/// and no guard starts, and a raised guard drops; once it ends both work again.
#[test]
fn a_hit_stun_refuses_swings_and_the_guard_and_drops_a_raised_guard() {
    let (mut app, ada) = app();
    equip(&mut app, "shield", EquipSlot::OffHand);
    send(&mut app, "melee.guard 1").unwrap();
    ok(&mut app, "assert.guard ada up");
    app.world_mut()
        .entity_mut(ada)
        .insert(HitStun { ticks_left: 20 });
    tick(&mut app);
    ok(&mut app, "assert.guard ada down");
    send(&mut app, "melee.guard 1").unwrap();
    ok(&mut app, "assert.guard ada down");
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 0");
    assert!(hits(&app).is_empty(), "no swing while reeling");
    let error = run_command_line(app.world_mut(), "assert.melee_ready ada")
        .expect_err("not ready while reeling");
    assert!(error.to_string().contains("reels from a hit"), "{error}");
    // The stun over (its owner, the health module, counts it down).
    app.world_mut()
        .entity_mut(ada)
        .insert(HitStun { ticks_left: 0 });
    ok(&mut app, "assert.melee_ready ada");
    send(&mut app, AT_RAT).unwrap();
    ok(&mut app, "assert.melee_swings ada 1");
}
