//! PvP rules with only Bevy and the contract crates: a player killed by a player reveals the killer
//! for a while (following it), to its whole area; other deaths reveal nothing.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetPose, NetZoneWide, RemoveNetEntity, RetiredEntity, SimulationRng,
    run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_pvp_rules::*;

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(PvpRulesConfig {
            reveal_seconds: 1.0,
            ..PvpRulesConfig::default()
        })
        .add_plugins(PvpRulesModulePlugin);
    app
}

fn fighter(app: &mut App, faction: CombatFaction, x: f32) -> Entity {
    app.world_mut()
        .spawn((faction, Transform::from_xyz(x, 0.9, 0.0)))
        .id()
}

fn die(app: &mut App, victim: Entity, faction: CombatFaction, killer: Option<Entity>) {
    app.world_mut().write_message(CombatantDied {
        victim,
        faction,
        killer,
        position: Vec3::ZERO,
    });
    app.world_mut().run_schedule(FixedUpdate);
}

fn reveals(app: &mut App) -> Vec<Vec3> {
    let world = app.world_mut();
    world
        .query_filtered::<(&MapMarker, &NetPose, Has<NetZoneWide>), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .filter(|(marker, ..)| marker.kind == MarkerKind::KillReveal)
        .map(|(_, pose, zone_wide)| {
            assert!(zone_wide, "the whole area sees it");
            pose.translation
        })
        .collect()
}

#[test]
fn a_reveal_is_seen_in_its_tick_without_waiting_for_the_frame_to_end() {
    let mut app = app();
    let killer = fighter(&mut app, CombatFaction::Player, 510.0);
    let victim = fighter(&mut app, CombatFaction::Player, 512.0);
    die(&mut app, victim, CombatFaction::Player, Some(killer));
    // No `Last`: a loaded server runs the next tick's script line in the same frame.
    run_command_line(app.world_mut(), "assert.kill_reveals_seen 1").unwrap();
}

#[test]
fn a_player_kill_reveals_the_killer_for_a_while_and_the_mark_follows_it() {
    let mut app = app();
    let killer = fighter(&mut app, CombatFaction::Player, 510.0);
    let victim = fighter(&mut app, CombatFaction::Player, 512.0);
    die(&mut app, victim, CombatFaction::Player, Some(killer));
    assert_eq!(reveals(&mut app), vec![Vec3::new(510.0, 0.0, 0.0)]);
    run_command_line(app.world_mut(), "assert.kill_reveals 1").unwrap();
    app.world_mut()
        .entity_mut(killer)
        .insert(Transform::from_xyz(520.0, 0.9, 4.0));
    app.world_mut().run_schedule(FixedUpdate);
    assert_eq!(reveals(&mut app), vec![Vec3::new(520.0, 0.0, 4.0)]);
    app.world_mut().run_schedule(Last);
    for _ in 0..70 {
        app.world_mut().run_schedule(FixedUpdate);
    }
    assert!(reveals(&mut app).is_empty(), "gone after a second");
    // Gone now, but this machine had it (crawler phase 6: scripts on loaded machines).
    app.world_mut().run_schedule(Last);
    run_command_line(app.world_mut(), "assert.kill_reveals 0").unwrap();
    run_command_line(app.world_mut(), "assert.kill_reveals_seen 1").unwrap();
    let error = run_command_line(app.world_mut(), "assert.kill_reveals_seen 2").unwrap_err();
    assert!(
        error.to_string().contains("1 different kill reveals"),
        "{error}"
    );
}

#[test]
fn a_still_mark_stays_where_the_killer_stood() {
    let mut app = app();
    app.insert_resource(PvpRulesConfig {
        follow_killer: false,
        reveal_seconds: 1.0,
    });
    let killer = fighter(&mut app, CombatFaction::Player, 510.0);
    let victim = fighter(&mut app, CombatFaction::Player, 512.0);
    die(&mut app, victim, CombatFaction::Player, Some(killer));
    app.world_mut()
        .entity_mut(killer)
        .insert(Transform::from_xyz(520.0, 0.9, 4.0));
    app.world_mut().run_schedule(FixedUpdate);
    assert_eq!(reveals(&mut app), vec![Vec3::new(510.0, 0.0, 0.0)]);
}

#[test]
fn monster_kills_and_kills_of_monsters_reveal_nothing() {
    let mut app = app();
    let player = fighter(&mut app, CombatFaction::Player, 510.0);
    let rat = fighter(&mut app, CombatFaction::Monster, 512.0);
    die(&mut app, player, CombatFaction::Player, Some(rat));
    die(&mut app, rat, CombatFaction::Monster, Some(player));
    die(&mut app, player, CombatFaction::Player, None);
    assert!(reveals(&mut app).is_empty());
    assert!(reveals_killer(
        CombatFaction::Player,
        Some(CombatFaction::Player)
    ));
    assert!(!reveals_killer(
        CombatFaction::Monster,
        Some(CombatFaction::Player)
    ));
}
