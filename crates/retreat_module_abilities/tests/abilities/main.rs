//! Abilities with only Bevy and the contract crates: knowing, paying, cooldowns and the effects
//! that need no physics (burst, heal, buff, dash).

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, CommandResult, NetCommandSender, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_abilities::*;

fn catalog() -> AbilityCatalog {
    let ability = |id: &str, mana, cooldown_seconds, effect| AbilityDef {
        id: id.to_string(),
        name: id.to_string(),
        mana,
        stamina: 0,
        cooldown_seconds,
        effect,
    };
    AbilityCatalog {
        abilities: vec![
            ability(
                "nova",
                10,
                2.0,
                AbilityEffect::Burst {
                    radius: 3.0,
                    damage: 10,
                },
            ),
            ability("mend", 5, 1.0, AbilityEffect::Heal { amount: 30 }),
            ability(
                "rally",
                0,
                0.0,
                AbilityEffect::Buff {
                    stat: StatKind::Strength,
                    amount: 5,
                    seconds: 1.0,
                },
            ),
            ability(
                "leap",
                0,
                0.0,
                AbilityEffect::Dash {
                    speed: 15.0,
                    seconds: 0.25,
                },
            ),
        ],
    }
}

#[derive(Resource, Default)]
struct Hits(Vec<(Entity, u32)>);

fn collect(mut hits: MessageReader<HitRequested>, mut seen: ResMut<Hits>) {
    for hit in hits.read() {
        seen.0.push((hit.target, hit.amount));
    }
}

fn app() -> (App, Entity, Entity) {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(catalog())
        .init_resource::<Hits>()
        .add_plugins(AbilitiesModulePlugin)
        .add_systems(FixedUpdate, collect.after(GameplaySystems::Act));
    let ada = app
        .world_mut()
        .spawn((
            Name::new("ada"),
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
            Transform::from_xyz(0.0, 1.0, 0.0),
            Health::full(100),
            CombatFaction::Player,
            Vitals::full(50, 20),
            KnownAbilities(vec![
                "nova".to_string(),
                "mend".to_string(),
                "rally".to_string(),
            ]),
        ))
        .id();
    let rat = app
        .world_mut()
        .spawn((
            Name::new("rat"),
            Transform::from_xyz(2.0, 1.0, 0.0),
            Health::full(20),
            CombatFaction::Monster,
        ))
        .id();
    app.world_mut().spawn((
        Name::new("far_rat"),
        Transform::from_xyz(9.0, 1.0, 0.0),
        Health::full(20),
        CombatFaction::Monster,
    ));
    tick(&mut app);
    (app, ada, rat)
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn cast(app: &mut App, ability: &str) -> CommandResult {
    app.world_mut().insert_resource(NetCommandSender(Some(0)));
    let result = run_command_line(app.world_mut(), &format!("abilities.cast {ability} 0 0"));
    app.world_mut().insert_resource(NetCommandSender(None));
    tick(app);
    result
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

#[test]
fn a_burst_hurts_what_is_near_costs_mana_and_waits_for_its_cooldown() {
    let (mut app, ada, rat) = app();
    cast(&mut app, "nova").unwrap();
    assert_eq!(
        app.world().resource::<Hits>().0,
        [(rat, 10)],
        "only the near rat"
    );
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().mana(), 10);
    cast(&mut app, "nova").unwrap();
    ok(&mut app, "assert.ability_casts ada 1");
    for _ in 0..128 {
        tick(&mut app);
    }
    cast(&mut app, "nova").unwrap();
    ok(&mut app, "assert.ability_casts ada 2");
    // No mana left for a third.
    for _ in 0..128 {
        tick(&mut app);
    }
    cast(&mut app, "nova").unwrap();
    ok(&mut app, "assert.ability_casts ada 2");
}

#[test]
fn only_known_abilities_are_cast() {
    let (mut app, _, _) = app();
    cast(&mut app, "leap").unwrap();
    ok(&mut app, "assert.ability_casts ada 0");
}

#[test]
fn heal_and_buff_act_on_the_caster_and_the_buff_runs_out() {
    let (mut app, ada, _) = app();
    let mut hurt = Health::full(100);
    hurt.apply_damage(50);
    app.world_mut().entity_mut(ada).insert(hurt);
    cast(&mut app, "mend").unwrap();
    assert_eq!(app.world().get::<Health>(ada).unwrap().current(), 80);
    cast(&mut app, "rally").unwrap();
    ok(&mut app, "assert.buff ada strength 5");
    assert!(
        app.world().get::<StopSprint>(ada).is_some(),
        "a cast cancels the sprint"
    );
    for _ in 0..64 {
        tick(&mut app);
    }
    ok(&mut app, "assert.buff ada strength 0");
}

#[test]
fn a_dash_pushes_the_caster_forward() {
    let (mut app, ada, _) = app();
    app.world_mut()
        .entity_mut(ada)
        .insert(KnownAbilities(vec!["leap".to_string()]));
    cast(&mut app, "leap").unwrap();
    let push = *app.world().get::<ForcedMotion>(ada).unwrap();
    assert_eq!(push.ticks_left, 16);
    assert!(push.velocity.z < -14.9, "{push:?}");
}

#[test]
fn an_ability_takes_effect_at_its_cast_time_and_not_before() {
    let (mut app, ada, rat) = app();
    // A cast's effect 0.35 s after it starts: 23 ticks.
    app.world_mut().insert_resource(AttackTiming {
        cast_seconds: 0.35,
        ..default()
    });
    cast(&mut app, "nova").unwrap();
    assert_eq!(
        app.world().get::<Vitals>(ada).unwrap().mana(),
        10,
        "paid at the start"
    );
    assert_eq!(app.world().get::<ShownActions>(ada).unwrap().abilities, 1);
    // `cast` ran one tick after the command.
    for _ in 1..23 {
        assert!(
            app.world().resource::<Hits>().0.is_empty(),
            "not before its time"
        );
        tick(&mut app);
    }
    assert!(app.world().resource::<Hits>().0.is_empty());
    tick(&mut app);
    assert_eq!(app.world().resource::<Hits>().0, [(rat, 10)]);
}

#[test]
fn a_caster_that_dies_before_the_effect_time_casts_nothing() {
    let (mut app, ada, _) = app();
    app.world_mut().insert_resource(AttackTiming {
        cast_seconds: 0.35,
        ..default()
    });
    cast(&mut app, "nova").unwrap();
    let mut health = *app.world().get::<Health>(ada).unwrap();
    health.apply_damage(1000);
    app.world_mut().entity_mut(ada).insert(health);
    for _ in 0..64 {
        tick(&mut app);
    }
    assert!(app.world().resource::<Hits>().0.is_empty());
}

#[test]
fn a_caster_hit_before_the_effect_time_casts_nothing() {
    let (mut app, ada, _) = app();
    app.world_mut().insert_resource(AttackTiming {
        cast_seconds: 0.35,
        ..default()
    });
    cast(&mut app, "nova").unwrap();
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
    assert!(app.world().resource::<Hits>().0.is_empty());
}

/// The hit reaction (the user's rule, 2026-12-09): no ability starts while the contract's
/// `HitStun` holds, and its cost is not spent.
#[test]
fn no_ability_is_cast_while_reeling_from_a_hit() {
    let (mut app, ada, _) = app();
    app.world_mut()
        .entity_mut(ada)
        .insert(HitStun { ticks_left: 20 });
    cast(&mut app, "nova").unwrap();
    ok(&mut app, "assert.ability_casts ada 0");
    assert!(app.world().resource::<Hits>().0.is_empty());
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().mana(), 20);
    app.world_mut()
        .entity_mut(ada)
        .insert(HitStun { ticks_left: 0 });
    cast(&mut app, "nova").unwrap();
    ok(&mut app, "assert.ability_casts ada 1");
}
