//! A kind's own sounds (`src/sounds.rs`): the bite's telegraph and snap, the hurt cry, idle
//! chitters, from shared counts, once per id.

use bevy::prelude::*;
use retreat_engine_api::{SoundEvent, SoundEvents};
use retreat_gameplay_api::*;
use retreat_module_monsters::*;

use super::{find, giant_rat, ok, player, rat_app, tick, ticks};

fn cue(name: &str) -> SoundCue {
    SoundCue::new(&format!("sounds/{name}.wav"), 0.5)
}

fn sounding_rat() -> MonsterKind {
    MonsterKind {
        sounds: MonsterSounds {
            bite_windup: Some(cue("rat_hiss")),
            bite: Some(cue("rat_bite")),
            hurt: Some(cue("rat_hit")),
            idle: vec![cue("rat_idle_1"), cue("rat_idle_2")],
            idle_every_seconds: 1.0,
            idle_reach: 15.0,
            ..MonsterSounds::default()
        },
        ..giant_rat()
    }
}

fn sounding_app() -> App {
    let mut app = rat_app();
    app.world_mut().resource_mut::<MonstersConfig>().kinds = vec![sounding_rat()];
    app
}

fn take(app: &mut App) -> Vec<SoundEvent> {
    std::mem::take(&mut app.world_mut().resource_mut::<SoundEvents>().requests)
}

fn ids(events: &[SoundEvent]) -> Vec<String> {
    events.iter().map(|event| event.id.clone()).collect()
}

#[test]
fn the_hiss_starts_with_the_windup_and_the_snap_lands_with_the_damage() {
    let mut app = sounding_app();
    tick(&mut app);
    let ada = player(&mut app, 501.0);
    ticks(&mut app, 41);
    ok(&mut app, "assert.monster_mode den windup");
    let start = take(&mut app);
    assert_eq!(ids(&start), ["monster_bite_windup/monster_den_1/1"]);
    assert_eq!(start[0].path, "sounds/rat_hiss.wav");
    assert!(start[0].at.is_some(), "heard where the rat is");
    ticks(&mut app, 31);
    assert!(take(&mut app).is_empty(), "nothing more during the wind-up");
    tick(&mut app);
    assert_eq!(app.world().resource::<super::Seen>().hits, [(ada, 6)]);
    let snap = take(&mut app);
    assert_eq!(
        ids(&snap),
        ["monster_bite/monster_den_1/1"],
        "in the damage's tick"
    );
    assert_eq!(snap[0].path, "sounds/rat_bite.wav");
}

fn hit_rat(app: &mut App, amount: u32, remaining: u32) {
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    app.world_mut().write_message(HitApplied {
        target: rat,
        attacker: None,
        amount,
        kind: HitKind::Melee,
        blocked: false,
        remaining,
    });
    if remaining == 0 {
        app.world_mut().write_message(CombatantDied {
            victim: rat,
            faction: CombatFaction::Monster,
            killer: None,
            position: Vec3::new(500.0, 0.3, 0.0),
        });
    }
    tick(app);
}

#[test]
fn a_hit_that_hurts_cries_and_a_killing_or_empty_hit_does_not() {
    let mut app = sounding_app();
    ticks(&mut app, 2);
    take(&mut app);
    hit_rat(&mut app, 5, 20);
    assert_eq!(ids(&take(&mut app)), ["monster_hurt/monster_den_1/1"]);
    hit_rat(&mut app, 0, 20);
    assert!(take(&mut app).is_empty(), "no points taken, no cry");
    hit_rat(&mut app, 20, 0);
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    assert_eq!(app.world().get::<Monster>(rat).unwrap().hurts, 1);
    assert!(
        !ids(&take(&mut app))
            .iter()
            .any(|id| id.starts_with("monster_hurt")),
        "the death is the health module's sound"
    );
}

#[test]
fn an_idle_rat_chitters_now_and_then_nearby_and_never_while_chasing() {
    let mut app = sounding_app();
    tick(&mut app);
    take(&mut app);
    // Ten seconds alone at home: one chitter about every second (0.75 to 1.25 s apart).
    let mut ticks_of = Vec::new();
    for at in 0..640 {
        tick(&mut app);
        for event in take(&mut app) {
            assert!(
                event.id.starts_with("monster_idle/monster_den_1/"),
                "{}",
                event.id
            );
            assert!(event.path.contains("rat_idle_"));
            assert_eq!(event.at.unwrap().reach, 15.0, "heard only nearby");
            ticks_of.push(at);
        }
    }
    assert!((8..=13).contains(&ticks_of.len()), "{ticks_of:?}");
    for pair in ticks_of.windows(2) {
        assert!((48..=80).contains(&(pair[1] - pair[0])), "{ticks_of:?}");
    }
    let rat = find(app.world_mut(), "monster_den_1").unwrap();
    assert_eq!(
        app.world().get::<Monster>(rat).unwrap().chitters as usize,
        ticks_of.len()
    );
    // Chasing and biting: no chitter for ten seconds.
    player(&mut app, 501.0);
    for _ in 0..640 {
        tick(&mut app);
        assert!(
            !ids(&take(&mut app))
                .iter()
                .any(|id| id.starts_with("monster_idle")),
            "no chitter while it fights"
        );
    }
}

#[test]
fn invalid_sounds_are_reported_naming_the_field() {
    let mut kind = sounding_rat();
    kind.sounds.idle_every_seconds = 0.0;
    kind.sounds.idle_reach = 2.0;
    kind.sounds.hurt = Some(SoundCue::new("sounds/rat_hit.wav", -1.0));
    let config = MonstersConfig {
        kinds: vec![kind],
        ..Default::default()
    };
    let problems = config.problems().join("\n");
    assert!(problems.contains("sounds.hurt"), "{problems}");
    assert!(problems.contains("sounds.idle_every_seconds"), "{problems}");
    assert!(problems.contains("sounds.idle_reach"), "{problems}");
    let silent = MonstersConfig {
        kinds: vec![giant_rat()],
        ..Default::default()
    };
    assert!(
        silent.problems().is_empty(),
        "the default is silent and valid"
    );
}
