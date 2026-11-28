//! Vitals with only Bevy and the contract crates: pools from stats, rest and regeneration.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, SimulationRng, run_command_line};
use retreat_gameplay_api::*;
use retreat_module_vitals::*;

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .add_plugins(VitalsModulePlugin);
    app
}

fn body(app: &mut App) -> Entity {
    app.world_mut()
        .spawn((
            Name::new("ada"),
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
        ))
        .id()
}

fn ticks(app: &mut App, count: u32) {
    for _ in 0..count {
        app.world_mut().run_schedule(FixedUpdate);
    }
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

#[test]
fn pools_start_full_from_stats_and_follow_them() {
    let mut app = app();
    let ada = body(&mut app);
    ticks(&mut app, 1);
    ok(&mut app, "assert.vitals ada 100 50");
    app.world_mut().entity_mut(ada).insert(CharacterStats {
        max_stamina: 120,
        max_mana: 80,
        ..Default::default()
    });
    ticks(&mut app, 1);
    ok(&mut app, "assert.vitals ada 120 80");
}

#[test]
fn stamina_rests_after_spending_then_regenerates_and_mana_always_does() {
    let mut app = app();
    let ada = body(&mut app);
    ticks(&mut app, 1);
    ok(&mut app, "vitals.set ada 0 0");
    let mut vitals = *app.world().get::<Vitals>(ada).unwrap();
    vitals.stamina_rest_ticks = 32;
    app.world_mut().entity_mut(ada).insert(vitals);
    ticks(&mut app, 32);
    let rested = *app.world().get::<Vitals>(ada).unwrap();
    assert_eq!(rested.stamina_milli, 0, "still resting");
    assert!(rested.mana_milli > 0, "mana regenerates at once");
    // About one second at 25 per second, then the pools fill up.
    ticks(&mut app, 64);
    ok(&mut app, "assert.vitals ada 25 2");
    ticks(&mut app, 64 * 10);
    ok(&mut app, "assert.vitals ada 100 22");
}

#[test]
fn the_dead_do_not_regenerate() {
    let mut app = app();
    let ada = body(&mut app);
    ticks(&mut app, 1);
    ok(&mut app, "vitals.set ada 0 0");
    let mut health = Health::full(10);
    health.apply_damage(10);
    app.world_mut().entity_mut(ada).insert(health);
    ticks(&mut app, 200);
    ok(&mut app, "assert.vitals ada 0 0");
}

#[test]
fn regeneration_per_tick_is_rounded_the_same_everywhere() {
    let tick = std::time::Duration::from_secs_f64(1.0 / 64.0);
    assert_eq!(milli_per_tick(25.0, tick), 391);
    let mut vitals = Vitals::full(10, 10);
    vitals.stamina_milli = 9_900;
    regenerate(&mut vitals, 391, 0);
    assert_eq!(vitals.stamina_milli, 10_000);
}
