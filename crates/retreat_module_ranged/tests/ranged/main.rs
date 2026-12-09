//! Ranged with only Bevy and the contract crates. A stand-in caster says a projectile's ball meets
//! the rat when the rat lies on its path within the step.

use bevy::prelude::*;
use retreat_engine_api::{
    CastHit, CommandRegistry, CommandResult, NetCommandSender, PhysicsCaster, RayCast,
    RetiredEntity, ShapeCast, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_ranged::*;

fn rat(world: &mut World) -> Option<(Entity, Vec3)> {
    world
        .query_filtered::<(Entity, &Name, &Transform), Without<RetiredEntity>>()
        .iter(world)
        .find(|(_, name, _)| name.as_str() == "rat")
        .map(|(entity, _, transform)| (entity, transform.translation))
}

/// Meets the rat (radius 0.4) when it is within the step, close to the line of flight.
fn on_path(world: &mut World, cast: &ShapeCast) -> Option<CastHit> {
    let (entity, at) = rat(world)?;
    let along = (at - cast.origin).dot(cast.direction);
    let off = (cast.origin + cast.direction * along).distance(at);
    let distance = (along - 0.4).max(0.0);
    (along >= 0.0 && distance <= cast.max_distance && off < 0.5).then(|| CastHit {
        entity,
        name: "rat".to_string(),
        distance,
        point: at,
        normal: Vec3::Y,
    })
}

fn no_ray(_: &mut World, _: &RayCast) -> Option<CastHit> {
    None
}

#[derive(Resource, Default)]
struct Hits(Vec<(Entity, u32, HitKind)>);

fn collect(mut hits: MessageReader<HitRequested>, mut seen: ResMut<Hits>) {
    for hit in hits.read() {
        seen.0.push((hit.target, hit.amount, hit.kind));
    }
}

fn weapon(id: &str, style: WeaponStyle, cost: u32) -> ItemBase {
    ItemBase {
        id: id.to_string(),
        name: id.to_string(),
        size: UVec2::new(1, 3),
        slots: vec![EquipSlot::MainHand],
        two_handed: true,
        max_stack: 1,
        weapon: Some(WeaponProfile {
            style,
            damage: 10,
            attack_seconds: 0.5,
            reach: 30.0,
            cost,
        }),
        ..Default::default()
    }
}

fn character() -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId("ada-1".to_string()),
        name: "Ada".to_string(),
        account: AccountId("ada".to_string()),
    }
}

fn app(held: &str) -> (App, Entity) {
    app_with(held, RangedConfig::default())
}

fn app_with(held: &str, config: RangedConfig) -> (App, Entity) {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .insert_resource(config)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(GridItemCatalog {
            bases: vec![
                weapon("bow", WeaponStyle::Bow, 8),
                weapon("staff", WeaponStyle::Staff, 12),
            ],
            rarities: vec![ItemRarity {
                id: "common".to_string(),
                name: "Common".to_string(),
                weight: 1,
                affixes: (0, 0),
                color: [1.0; 3],
            }],
            affixes: Vec::new(),
        })
        .insert_resource(PhysicsCaster {
            ray: no_ray,
            shape: on_path,
        })
        .init_resource::<Hits>()
        .add_plugins(RangedModulePlugin)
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
            Vitals::full(20, 20),
            CharacterStats {
                ranged_power: 200,
                spell_power: 100,
                ..Default::default()
            },
        ))
        .id();
    app.world_mut().spawn((
        Name::new("rat"),
        Transform::from_xyz(0.0, 1.3, -10.0),
        Health::full(20),
        CombatFaction::Monster,
    ));
    let equipment = container_id(ContainerKind::Equipment, &character().id);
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
    spawn_item(
        app.world_mut(),
        PlacedItem {
            item: GridItem {
                uid: ItemUid(1),
                base: held.to_string(),
                rarity: "common".to_string(),
                affixes: Vec::new(),
                level_requirement: 1,
                quantity: 1,
                size: UVec2::new(1, 3),
            },
            place: ItemPlace {
                container: equipment,
                x: EquipSlot::MainHand.index(),
                y: 0,
                rotated: false,
            },
        },
        PlayerId(0),
    );
    tick(&mut app);
    (app, ada)
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn send(app: &mut App, line: &str) -> CommandResult {
    app.world_mut().insert_resource(NetCommandSender(Some(0)));
    let result = run_command_line(app.world_mut(), line);
    app.world_mut().insert_resource(NetCommandSender(None));
    result
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

#[test]
fn an_arrow_flies_to_what_it_meets_and_costs_stamina() {
    let (mut app, ada) = app("bow");
    send(&mut app, "ranged.shoot 0 0").unwrap();
    ok(&mut app, "assert.ranged_shots ada 1");
    ok(&mut app, "assert.projectiles 1");
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 12);
    // 10 m at 45 m/s: well within half a second.
    for _ in 0..32 {
        tick(&mut app);
    }
    ok(&mut app, "assert.projectiles 0");
    let rat = rat(app.world_mut()).unwrap().0;
    assert_eq!(
        app.world().resource::<Hits>().0,
        [(rat, 20, HitKind::Ranged)]
    );
}

#[test]
fn a_staff_bolt_costs_mana_and_nothing_flies_without_it() {
    let (mut app, ada) = app("staff");
    send(&mut app, "ranged.shoot 0 0").unwrap();
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().mana(), 8);
    for _ in 0..64 {
        tick(&mut app);
    }
    send(&mut app, "ranged.shoot 0 0").unwrap();
    ok(&mut app, "assert.ranged_shots ada 1");
    let rat = rat(app.world_mut()).unwrap().0;
    assert_eq!(
        app.world().resource::<Hits>().0,
        [(rat, 10, HitKind::Spell)]
    );
}

#[test]
fn a_shot_into_nothing_ends_at_its_reach() {
    let (mut app, _) = app("bow");
    send(&mut app, "ranged.shoot 3.14159 0").unwrap();
    for _ in 0..80 {
        tick(&mut app);
    }
    ok(&mut app, "assert.projectiles 0");
    assert!(app.world().resource::<Hits>().0.is_empty());
}

/// The sound ids and files asked for since the last call.
fn heard(app: &mut App) -> Vec<(String, String)> {
    std::mem::take(
        &mut app
            .world_mut()
            .resource_mut::<retreat_engine_api::SoundEvents>()
            .requests,
    )
    .into_iter()
    .map(|event| (event.id, event.path))
    .collect()
}

fn cues() -> RangedConfig {
    RangedConfig {
        bow_sound: Some(SoundCue::new("sounds/bow.wav", 0.5)),
        bolt_sound: Some(SoundCue::new("sounds/bolt.wav", 0.5)),
        ..RangedConfig::default()
    }
}

#[test]
fn a_bow_shot_and_a_bolt_each_have_their_sound_once() {
    for (held, file, what) in [
        ("bow", "sounds/bow.wav", "bow"),
        ("staff", "sounds/bolt.wav", "bolt"),
    ] {
        let (mut app, ada) = app_with(held, cues());
        tick(&mut app);
        assert!(heard(&mut app).is_empty());
        send(&mut app, "ranged.shoot 3.14159 0").unwrap();
        tick(&mut app);
        assert_eq!(
            heard(&mut app),
            [(format!("{what}/ada/1"), file.to_string())]
        );
        for _ in 0..20 {
            tick(&mut app);
        }
        assert!(heard(&mut app).is_empty(), "a shot is heard once");
        let state = *app.world().get::<RangedState>(ada).unwrap();
        assert_eq!((state.shots, state.bolts), (1, u32::from(held == "staff")));
    }
}

#[test]
fn shots_are_silent_by_default() {
    let (mut app, _) = app("bow");
    send(&mut app, "ranged.shoot 3.14159 0").unwrap();
    tick(&mut app);
    ok(&mut app, "assert.ranged_shots ada 1");
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid RangedConfig: bolt_sound")]
fn a_too_loud_bolt_names_its_field() {
    let _ = app_with(
        "staff",
        RangedConfig {
            bolt_sound: Some(SoundCue::new("sounds/bolt.wav", 99.0)),
            ..RangedConfig::default()
        },
    );
}

#[test]
fn a_shot_leaves_at_its_release_time_and_not_before() {
    let (mut app, ada) = app("bow");
    // Released at 0.6 of the bow's attack time: the test bow takes 0.5 s, so 0.3 s = 20 ticks.
    app.world_mut().insert_resource(AttackTiming {
        bow: 0.6,
        ..default()
    });
    let attack_seconds = 0.5;
    let delay = (0.6_f32 * attack_seconds * 64.0).ceil() as usize;
    send(&mut app, "ranged.shoot 0 0").unwrap();
    // Paid and drawing (the animation's count rose); nothing flies, nothing counted as shot.
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 12);
    assert_eq!(app.world().get::<ShownActions>(ada).unwrap().attacks, 1);
    for _ in 0..delay {
        tick(&mut app);
        ok(&mut app, "assert.projectiles 0");
        ok(&mut app, "assert.ranged_shots ada 0");
    }
    tick(&mut app);
    ok(&mut app, "assert.projectiles 1");
    ok(&mut app, "assert.ranged_shots ada 1");
}

#[test]
fn a_shooter_that_dies_before_the_release_shoots_nothing() {
    let (mut app, ada) = app("bow");
    app.world_mut().insert_resource(AttackTiming {
        bow: 0.6,
        ..default()
    });
    send(&mut app, "ranged.shoot 0 0").unwrap();
    tick(&mut app);
    let mut health = *app.world().get::<Health>(ada).unwrap();
    health.apply_damage(1000);
    app.world_mut().entity_mut(ada).insert(health);
    for _ in 0..64 {
        tick(&mut app);
    }
    ok(&mut app, "assert.projectiles 0");
    ok(&mut app, "assert.ranged_shots ada 0");
}

#[test]
fn a_shooter_hit_before_the_release_shoots_nothing() {
    let (mut app, ada) = app("bow");
    app.world_mut().insert_resource(AttackTiming {
        bow: 0.6,
        ..default()
    });
    send(&mut app, "ranged.shoot 0 0").unwrap();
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
    ok(&mut app, "assert.projectiles 0");
    ok(&mut app, "assert.ranged_shots ada 0");
}

/// The hit reaction (the user's rule, 2026-12-09): no shot starts while the contract's `HitStun`
/// holds, and nothing is spent.
#[test]
fn no_shot_starts_while_reeling_from_a_hit() {
    let (mut app, ada) = app("bow");
    app.world_mut()
        .entity_mut(ada)
        .insert(HitStun { ticks_left: 20 });
    send(&mut app, "ranged.shoot 0 0").unwrap();
    ok(&mut app, "assert.ranged_shots ada 0");
    ok(&mut app, "assert.projectiles 0");
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 20);
    app.world_mut()
        .entity_mut(ada)
        .insert(HitStun { ticks_left: 0 });
    send(&mut app, "ranged.shoot 0 0").unwrap();
    ok(&mut app, "assert.ranged_shots ada 1");
}
