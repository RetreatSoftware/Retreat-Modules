//! Hits, blocks and deaths are heard once each, from the synced counts (crawler phase 6).

use super::*;
use retreat_engine_api::SoundEvents;

fn sound_app(config: CrawlerHealthConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(config)
        .add_plugins(CrawlerHealthModulePlugin)
        .insert_resource(MapAreas(vec![
            area("city", 0.0, true, true),
            area("dungeon", 500.0, false, false),
        ]));
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

fn cues() -> CrawlerHealthConfig {
    CrawlerHealthConfig {
        hit_sound: Some(SoundCue::new("sounds/hit.wav", 0.5)),
        block_sound: Some(SoundCue::new("sounds/block.wav", 0.5)),
        death_sound: Some(SoundCue::new("sounds/death.wav", 0.5)),
        ..CrawlerHealthConfig::default()
    }
}

/// The ids, files and places asked for since the last call.
fn heard(app: &mut App) -> Vec<(String, String, Option<Vec3>)> {
    std::mem::take(&mut app.world_mut().resource_mut::<SoundEvents>().requests)
        .into_iter()
        .map(|event| (event.id, event.path, event.at.map(|at| at.position)))
        .collect()
}

#[test]
fn hits_blocks_and_deaths_are_heard_once_each() {
    let mut app = sound_app(cues());
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 502.0);
    tick(&mut app);
    tick(&mut app);
    assert!(heard(&mut app).is_empty(), "nothing happened yet");

    hit(&mut app, ada, Some(rat), 10, Vec3::new(500.0, 1.0, 2.0));
    let ada_at = Some(Vec3::new(500.0, 1.0, 0.0));
    assert_eq!(
        heard(&mut app),
        [(
            "hit/ada/1".to_string(),
            "sounds/hit.wav".to_string(),
            ada_at
        )]
    );
    tick(&mut app);
    assert!(heard(&mut app).is_empty(), "a hit is heard once");

    app.world_mut().entity_mut(ada).insert((
        Guard {
            raised: true,
            arc_degrees: 120.0,
            stamina_per_block: 10,
        },
        Vitals::full(50, 0),
    ));
    hit(&mut app, ada, Some(rat), 10, Vec3::new(500.0, 1.0, -2.0));
    assert_eq!(
        heard(&mut app),
        [(
            "block/ada/1".to_string(),
            "sounds/block.wav".to_string(),
            ada_at
        )],
        "a blocked hit is a block, not a hit"
    );

    // The rat leaves in the tick it dies, so its death is heard from its killer, at the rat.
    hit(&mut app, rat, Some(ada), 100, Vec3::ZERO);
    assert_eq!(
        heard(&mut app),
        [(
            "kill/ada/1".to_string(),
            "sounds/death.wav".to_string(),
            Some(Vec3::new(502.0, 1.0, 0.0))
        )]
    );

    // This machine's own death is heard everywhere (guard down: the world's hit comes from the
    // front).
    app.world_mut().entity_mut(ada).insert(Guard::default());
    ok(&mut app, "crawler_health.hurt ada 500");
    tick(&mut app);
    assert_eq!(
        heard(&mut app),
        [(
            "death/ada/1".to_string(),
            "sounds/death.wav".to_string(),
            None
        )]
    );
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "nothing repeats");
    let counts = app.world().get::<CombatSoundCounts>(ada).copied().unwrap();
    assert_eq!(
        (counts.hits, counts.blocks, counts.deaths, counts.kills),
        (1, 1, 1, 1)
    );
}

#[test]
fn another_players_death_is_heard_where_it_happened() {
    let mut app = sound_app(cues());
    player(&mut app, "ada", 500.0);
    let bob = app
        .world_mut()
        .spawn((
            Name::new("bob"),
            PlayerId(1),
            PlayingCharacter {
                id: CharacterId("bob-1".to_string()),
                name: "bob".to_string(),
                account: AccountId("bob".to_string()),
            },
            Transform::from_xyz(510.0, 1.0, 0.0),
            LookAngles::default(),
        ))
        .id();
    tick(&mut app);
    tick(&mut app);
    ok(&mut app, "crawler_health.hurt bob 500");
    tick(&mut app);
    // Sent home in the same tick: the place of the death is kept.
    app.world_mut()
        .entity_mut(bob)
        .insert(Transform::from_xyz(0.0, 1.0, 0.0));
    tick(&mut app);
    assert_eq!(
        heard(&mut app),
        [(
            "death/bob/1".to_string(),
            "sounds/death.wav".to_string(),
            Some(Vec3::new(510.0, 1.0, 0.0))
        )]
    );
}

#[test]
fn the_default_config_is_silent() {
    let mut app = sound_app(CrawlerHealthConfig::default());
    let ada = player(&mut app, "ada", 500.0);
    let rat = monster(&mut app, "rat", 502.0);
    tick(&mut app);
    hit(&mut app, ada, Some(rat), 10, Vec3::new(500.0, 1.0, 2.0));
    hit(&mut app, rat, Some(ada), 100, Vec3::ZERO);
    ok(&mut app, "crawler_health.hurt ada 500");
    tick(&mut app);
    assert!(heard(&mut app).is_empty());
    let counts = app.world().get::<CombatSoundCounts>(ada).copied().unwrap();
    assert_eq!((counts.hits, counts.kills, counts.deaths), (1, 1, 1));
}

#[test]
#[should_panic(expected = "invalid CrawlerHealthConfig: hit_sound")]
fn a_too_loud_cue_names_its_field() {
    let _ = sound_app(CrawlerHealthConfig {
        hit_sound: Some(SoundCue::new("sounds/hit.wav", 99.0)),
        ..CrawlerHealthConfig::default()
    });
}

fn bob(app: &mut App) -> Entity {
    app.world_mut()
        .spawn((
            Name::new("bob"),
            PlayerId(1),
            PlayingCharacter {
                id: CharacterId("bob-1".to_string()),
                name: "bob".to_string(),
                account: AccountId("bob".to_string()),
            },
            Transform::from_xyz(501.0, 1.0, 0.0),
            LookAngles::default(),
        ))
        .id()
}

/// A player killed by a player (both in the dungeon): the victim leaves at once, so the others
/// hear it from the killer; the victim's own machine hears its own death, once.
#[test]
fn a_player_kill_is_heard_from_the_killer_and_by_the_victim_itself() {
    for (local, expected) in [
        (
            0,
            ("kill/ada/1".to_string(), Some(Vec3::new(501.0, 1.0, 0.0))),
        ),
        (1, ("death/bob/1".to_string(), None)),
        (
            2,
            ("kill/ada/1".to_string(), Some(Vec3::new(501.0, 1.0, 0.0))),
        ),
    ] {
        let mut app = sound_app(cues());
        app.world_mut()
            .insert_resource(SoloPlayer(Some(PlayerId(local))));
        let ada = player(&mut app, "ada", 500.0);
        let bob = bob(&mut app);
        tick(&mut app);
        tick(&mut app);
        hit(&mut app, bob, Some(ada), 500, Vec3::new(500.0, 1.0, 0.0));
        let ids: Vec<(String, Option<Vec3>)> = heard(&mut app)
            .into_iter()
            .map(|(id, _, at)| (id, at))
            .collect();
        assert_eq!(ids, [expected], "this machine plays player {local}");
    }
}
