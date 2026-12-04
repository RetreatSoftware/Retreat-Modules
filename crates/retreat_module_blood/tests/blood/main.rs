//! Blood with only Bevy and the contract crates.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, NetReplaying, run_command_line};
use retreat_gameplay_api::*;
use retreat_module_blood::*;

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .add_plugins(BloodModulePlugin);
    app
}

fn body(app: &mut App, faction: CombatFaction) -> Entity {
    app.world_mut()
        .spawn((
            Health::full(100),
            faction,
            Transform::from_xyz(1.0, 1.0, 0.0),
        ))
        .id()
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn hurt(app: &mut App, entity: Entity, amount: u32) {
    app.world_mut()
        .get_mut::<Health>(entity)
        .unwrap()
        .apply_damage(amount);
    tick(app);
}

fn sprays(app: &App) -> u64 {
    app.world().resource::<BloodLog>().sprays
}

fn drops(app: &mut App) -> usize {
    app.world_mut()
        .query::<&BloodDrop>()
        .iter(app.world())
        .count()
}

#[test]
fn players_and_monsters_bleed_on_every_lost_hit_point_and_the_drops_go() {
    let mut app = app();
    let player = body(&mut app, CombatFaction::Player);
    let monster = body(&mut app, CombatFaction::Monster);
    tick(&mut app);
    assert_eq!(sprays(&app), 0, "the first sight is silent");
    hurt(&mut app, player, 10);
    assert_eq!(sprays(&app), 1);
    assert!(drops(&mut app) > 0);
    let mut named = app.world_mut().query_filtered::<&Name, With<BloodDrop>>();
    assert!(
        named.iter(app.world()).count() > 0,
        "only named entities are drawn"
    );
    hurt(&mut app, monster, 100);
    assert_eq!(sprays(&app), 2, "the lethal hit bleeds too");
    for _ in 0..60 {
        tick(&mut app);
    }
    assert_eq!(sprays(&app), 2);
    assert_eq!(drops(&mut app), 0);
    run_command_line(app.world_mut(), "assert.blood_sprays 2").unwrap();
}

#[test]
fn healing_a_new_maximum_and_replays_do_not_bleed() {
    let mut app = app();
    let player = body(&mut app, CombatFaction::Player);
    tick(&mut app);
    hurt(&mut app, player, 0);
    app.world_mut()
        .get_mut::<Health>(player)
        .unwrap()
        .set_max(50);
    tick(&mut app);
    app.world_mut().get_mut::<Health>(player).unwrap().restore();
    tick(&mut app);
    app.world_mut().resource_mut::<NetReplaying>().0 = true;
    hurt(&mut app, player, 10);
    assert_eq!(sprays(&app), 0);
}
