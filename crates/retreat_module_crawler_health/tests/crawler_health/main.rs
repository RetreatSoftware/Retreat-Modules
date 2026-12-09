//! Crawler health with only Bevy and the contract crates: hit points from stats, area rules,
//! guards, death without respawn and the test heal.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, Intangible, SimulationRng, run_command_line};
use retreat_gameplay_api::*;
use retreat_module_crawler_health::*;

mod sounds;

fn area(id: &str, x: f32, safe: bool, home: bool) -> Area {
    Area {
        id: AreaId(id.to_string()),
        name: id.to_string(),
        rules: AreaRules {
            safe,
            pvp: !safe,
            tier: 1,
            max_entry_level: None,
        },
        min: Vec2::new(x - 50.0, -50.0),
        max: Vec2::new(x + 50.0, 50.0),
        home,
    }
}

/// Counts deaths (the message is read in the same tick).
#[derive(Resource, Default)]
struct Deaths(Vec<(Entity, Option<Entity>)>);

fn count_deaths(mut died: MessageReader<CombatantDied>, mut deaths: ResMut<Deaths>) {
    for death in died.read() {
        deaths.0.push((death.victim, death.killer));
    }
}

fn app() -> App {
    app_with(CrawlerHealthConfig::default())
}

fn app_with(config: CrawlerHealthConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .insert_resource(config)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .add_plugins(CrawlerHealthModulePlugin)
        .insert_resource(MapAreas(vec![
            area("city", 0.0, true, true),
            area("dungeon", 500.0, false, false),
        ]))
        .init_resource::<Deaths>()
        .add_systems(FixedUpdate, count_deaths.after(GameplaySystems::Damage));
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

fn player(app: &mut App, name: &str, x: f32) -> Entity {
    app.world_mut()
        .spawn((
            Name::new(name.to_string()),
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId(format!("{name}-1")),
                name: name.to_string(),
                account: AccountId(name.to_string()),
            },
            Transform::from_xyz(x, 1.0, 0.0),
            LookAngles::default(),
        ))
        .id()
}

fn monster(app: &mut App, name: &str, x: f32) -> Entity {
    app.world_mut()
        .spawn((
            Name::new(name.to_string()),
            Health::full(40),
            CombatFaction::Monster,
            Transform::from_xyz(x, 1.0, 0.0),
        ))
        .id()
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

fn hit(app: &mut App, target: Entity, attacker: Option<Entity>, amount: u32, from: Vec3) {
    app.world_mut().write_message(HitRequested {
        target,
        attacker,
        amount,
        kind: HitKind::Melee,
        from,
    });
    tick(app);
}

fn health(app: &App, entity: Entity) -> u32 {
    app.world().get::<Health>(entity).unwrap().current()
}

#[test]
fn players_get_hit_points_from_their_stats_and_keep_what_they_miss() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    tick(&mut app);
    assert_eq!(health(&app, ada), 100, "the default without stats");
    assert_eq!(
        app.world().get::<CombatFaction>(ada),
        Some(&CombatFaction::Player)
    );
    ok(&mut app, "crawler_health.hurt ada 30");
    tick(&mut app);
    app.world_mut().entity_mut(ada).insert(CharacterStats {
        max_health: 150,
        ..Default::default()
    });
    tick(&mut app);
    let now = app.world().get::<Health>(ada).unwrap();
    assert_eq!((now.current(), now.max()), (120, 150));
}

#[test]
fn areas_decide_who_may_hurt_whom() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let bob = player(&mut app, "bob", 501.0);
    let cid = player(&mut app, "cid", 0.0);
    let rat = monster(&mut app, "rat", 502.0);
    let wolf = monster(&mut app, "wolf", 503.0);
    tick(&mut app);
    hit(&mut app, rat, Some(ada), 10, Vec3::ZERO);
    assert_eq!(health(&app, rat), 30, "a player hurts a monster");
    hit(&mut app, ada, Some(rat), 10, Vec3::new(502.0, 1.0, 0.0));
    assert_eq!(health(&app, ada), 90, "a monster hurts a player");
    hit(&mut app, bob, Some(ada), 10, Vec3::ZERO);
    assert_eq!(health(&app, bob), 90, "PvP in the dungeon");
    hit(&mut app, wolf, Some(rat), 10, Vec3::ZERO);
    assert_eq!(health(&app, wolf), 40, "monsters never hurt monsters");
    hit(&mut app, cid, Some(rat), 10, Vec3::ZERO);
    assert_eq!(health(&app, cid), 100, "nobody is hurt in the city");
    hit(&mut app, ada, Some(ada), 10, Vec3::ZERO);
    assert_eq!(health(&app, ada), 90, "nobody hurts itself");
}

#[test]
fn a_raised_guard_blocks_the_front_while_it_has_the_stamina() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 500.0);
    app.world_mut().entity_mut(ada).insert((
        Guard {
            raised: true,
            arc_degrees: 120.0,
            stamina_per_block: 10,
        },
        Vitals::full(15, 0),
    ));
    tick(&mut app);
    // Yaw 0 looks along -Z: in front is negative z.
    let front = Vec3::new(500.0, 1.0, -2.0);
    let behind = Vec3::new(500.0, 1.0, 2.0);
    hit(&mut app, ada, Some(rat), 20, front);
    assert_eq!(health(&app, ada), 100, "blocked");
    assert_eq!(app.world().get::<Vitals>(ada).unwrap().stamina(), 5);
    hit(&mut app, ada, Some(rat), 20, behind);
    assert_eq!(health(&app, ada), 80, "from behind");
    hit(&mut app, ada, Some(rat), 20, front);
    assert_eq!(health(&app, ada), 60, "not enough stamina to block");
}

#[test]
fn the_last_hit_point_kills_once_and_the_test_heal_revives() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 501.0);
    tick(&mut app);
    hit(&mut app, rat, Some(ada), 100, Vec3::ZERO);
    hit(&mut app, rat, Some(ada), 100, Vec3::ZERO);
    assert_eq!(app.world().resource::<Deaths>().0, [(rat, Some(ada))]);
    ok(&mut app, "assert.crawler_dead rat");
    ok(&mut app, "crawler_health.hurt ada 500");
    tick(&mut app);
    ok(&mut app, "assert.crawler_dead ada");
    assert!(app.world().get::<Intangible>(ada).is_some());
    assert!(
        app.world().get::<Intangible>(rat).is_none(),
        "monsters are the monsters module's"
    );
    // Still dead much later: no respawn timer.
    for _ in 0..500 {
        tick(&mut app);
    }
    ok(&mut app, "assert.crawler_dead ada");
    ok(&mut app, "crawler_health.test_heal");
    ok(&mut app, "assert.crawler_health ada 100");
    assert!(app.world().get::<Intangible>(ada).is_none());
    assert!(run_command_line(app.world_mut(), "assert.crawler_health ada 5").is_err());
}

#[test]
fn a_player_recovers_only_a_share_of_what_it_lost_slowly() {
    let mut app = app();
    player(&mut app, "ada", 500.0);
    tick(&mut app);
    ok(&mut app, "crawler_health.hurt ada 50");
    tick(&mut app);
    ok(&mut app, "assert.crawler_health ada 50");
    ok(&mut app, "assert.crawler_health_below ada 51");
    let error = run_command_line(app.world_mut(), "assert.crawler_health_below ada 50")
        .unwrap_err()
        .to_string();
    assert!(error.contains("expected fewer than 50"), "{error}");
    // 30% of 50 at 0.5 per second: 15 points within 30 seconds, then nothing more.
    for _ in 0..(64 * 10) {
        tick(&mut app);
    }
    ok(&mut app, "assert.crawler_health ada 55");
    for _ in 0..(64 * 60) {
        tick(&mut app);
    }
    ok(&mut app, "assert.crawler_health ada 65");
}

#[test]
fn party_members_never_hurt_each_other_even_where_pvp_is_on() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let bob = player(&mut app, "bob", 501.0);
    let cid = player(&mut app, "cid", 502.0);
    tick(&mut app);
    app.world_mut()
        .entity_mut(ada)
        .insert(PartyMember { party: 7 });
    app.world_mut()
        .entity_mut(bob)
        .insert(PartyMember { party: 7 });
    app.world_mut()
        .entity_mut(cid)
        .insert(PartyMember { party: 8 });
    hit(&mut app, bob, Some(ada), 10, Vec3::ZERO);
    assert_eq!(health(&app, bob), 100, "one party");
    hit(&mut app, cid, Some(ada), 10, Vec3::ZERO);
    assert_eq!(
        health(&app, cid),
        90,
        "another party is fair game in the dungeon"
    );
}

#[test]
fn no_hit_lands_on_a_protected_arrival() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 502.0);
    tick(&mut app);
    app.world_mut()
        .entity_mut(ada)
        .insert(Protection { ticks_left: 100 });
    hit(&mut app, ada, Some(rat), 30, Vec3::new(502.0, 1.0, 0.0));
    tick(&mut app);
    assert_eq!(health(&app, ada), 100, "protected");
    app.world_mut().entity_mut(ada).remove::<Protection>();
    hit(&mut app, ada, Some(rat), 30, Vec3::new(502.0, 1.0, 0.0));
    tick(&mut app);
    assert_eq!(health(&app, ada), 70);
}

#[test]
fn a_revive_request_brings_the_dead_back_with_full_health() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 502.0);
    tick(&mut app);
    hit(&mut app, ada, Some(rat), 500, Vec3::new(502.0, 1.0, 0.0));
    tick(&mut app);
    assert_eq!(health(&app, ada), 0);
    assert!(app.world().get::<Intangible>(ada).is_some());
    app.world_mut()
        .write_message(ReviveRequested { target: ada });
    tick(&mut app);
    assert_eq!(health(&app, ada), 100);
    assert!(app.world().get::<Intangible>(ada).is_none());
}

#[test]
fn the_health_line_steps_aside_for_a_hud_that_draws_hit_points() {
    let mut app = app();
    player(&mut app, "ada", 0.0);
    tick(&mut app);
    app.update();
    let shown = |app: &App| {
        app.world()
            .resource::<retreat_engine_api::UiHud>()
            .widget(HEALTH_WIDGET)
            .unwrap()
            .visible
    };
    assert!(shown(&app));
    app.world_mut()
        .resource_mut::<ReadoutsCovered>()
        .0
        .push(ReadoutFact::Health);
    app.update();
    assert!(!shown(&app), "covered by the HUD");
}

fn stun(app: &App, entity: Entity) -> u32 {
    app.world()
        .get::<HitStun>(entity)
        .map_or(0, |stun| stun.ticks_left)
}

/// The hit reaction (the user's rule, 2026-12-09): a hit that takes hit points stuns a player for
/// `hit_stun_seconds` (0.5 s = 32 ticks at 64 Hz), counted down every tick; another hit starts it
/// again in full. Monsters, blocked hits and the dead are never stunned.
#[test]
fn a_hit_stuns_a_player_for_its_reaction_and_another_hit_starts_it_again() {
    let mut app = app_with(CrawlerHealthConfig {
        hit_stun_seconds: 0.5,
        ..Default::default()
    });
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 502.0);
    tick(&mut app);
    hit(&mut app, ada, Some(rat), 10, Vec3::new(502.0, 1.0, 0.0));
    assert_eq!(stun(&app, ada), 32, "stunned in the hit's tick");
    ok(&mut app, "assert.hit_stun ada on");
    assert!(run_command_line(app.world_mut(), "assert.hit_stun ada off").is_err());
    tick(&mut app);
    assert_eq!(stun(&app, ada), 31);
    for _ in 0..10 {
        tick(&mut app);
    }
    assert_eq!(stun(&app, ada), 21);
    hit(&mut app, ada, Some(rat), 10, Vec3::new(502.0, 1.0, 0.0));
    assert_eq!(stun(&app, ada), 32, "a new hit starts the reaction again");
    for _ in 0..40 {
        tick(&mut app);
    }
    assert_eq!(stun(&app, ada), 0, "over");
    ok(&mut app, "assert.hit_stun ada off");
    assert!(run_command_line(app.world_mut(), "assert.hit_stun ada on").is_err());
    assert!(!is_stunned(app.world().get::<HitStun>(ada)));

    hit(&mut app, rat, Some(ada), 10, Vec3::new(500.0, 1.0, 0.0));
    assert!(
        app.world().get::<HitStun>(rat).is_none(),
        "monsters keep their own flinch rules"
    );

    // A blocked hit takes nothing and does not stun.
    app.world_mut().entity_mut(ada).insert((
        Guard {
            raised: true,
            arc_degrees: 120.0,
            stamina_per_block: 1,
        },
        Vitals::full(30, 0),
    ));
    hit(&mut app, ada, Some(rat), 10, Vec3::new(500.0, 1.0, -3.0));
    assert_eq!(stun(&app, ada), 0, "blocked: no reaction");
}

#[test]
fn without_a_stun_time_nobody_is_stunned() {
    let mut app = app();
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 502.0);
    tick(&mut app);
    hit(&mut app, ada, Some(rat), 10, Vec3::new(502.0, 1.0, 0.0));
    assert_eq!(health(&app, ada), 90);
    assert_eq!(stun(&app, ada), 0);
}
