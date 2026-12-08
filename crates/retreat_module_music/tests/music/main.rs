//! Music with only Bevy and the contract crates.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, SoundPlayback, run_command_line};
use retreat_gameplay_api::*;
use retreat_module_music::*;

const HOLD: u32 = 10;

fn after(situations: &[Situation]) -> MusicMood {
    situations
        .iter()
        .fold(MoodState::default(), |state, situation| {
            next_mood(state, *situation, HOLD)
        })
        .mood
}

const CALM: Situation = Situation::Danger { fight: None };
const FIGHT: Situation = Situation::Danger { fight: Some(false) };
const BOSS: Situation = Situation::Danger { fight: Some(true) };

#[test]
fn a_fight_starts_at_once_and_ends_after_the_hold() {
    assert_eq!(after(&[CALM]), MusicMood::Dungeon);
    assert_eq!(after(&[CALM, FIGHT]), MusicMood::Combat);
    assert_eq!(after(&[FIGHT, BOSS]), MusicMood::Boss);
    let mut waiting = vec![FIGHT];
    waiting.extend([CALM; HOLD as usize - 1]);
    assert_eq!(after(&waiting), MusicMood::Combat, "still held");
    waiting.push(CALM);
    assert_eq!(after(&waiting), MusicMood::Dungeon);
}

#[test]
fn a_fight_that_comes_back_restarts_the_hold() {
    let mut run = vec![BOSS];
    run.extend([CALM; HOLD as usize - 1]);
    run.push(BOSS);
    run.extend([FIGHT; HOLD as usize - 1]);
    assert_eq!(after(&run), MusicMood::Boss);
    run.push(FIGHT);
    assert_eq!(after(&run), MusicMood::Combat);
}

#[test]
fn leaving_the_danger_ends_the_fight_music_at_once() {
    assert_eq!(after(&[BOSS, Situation::SafeArea]), MusicMood::Safe);
    assert_eq!(after(&[BOSS, Situation::NoCharacter]), MusicMood::Menu);
}

#[test]
fn a_fade_stops_at_its_target() {
    assert_eq!(fade_towards(0.0, 1.0, 0.4), 0.4);
    assert_eq!(fade_towards(0.8, 1.0, 0.4), 1.0);
    assert_eq!(fade_towards(0.2, 0.0, 0.4), 0.0);
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(MusicConfig {
            menu: Some(SoundCue::new("music/city.wav", 0.5)),
            fade_seconds: 0.1,
            ..default()
        })
        .add_plugins(MusicModulePlugin);
    app
}

fn run(app: &mut App, ticks: u32) {
    for _ in 0..ticks {
        app.world_mut().run_schedule(FixedUpdate);
    }
}

fn loops(app: &mut App) -> Vec<(String, f32, bool)> {
    app.world_mut()
        .query::<(&Name, &SoundPlayback)>()
        .iter(app.world())
        .map(|(name, sound)| (name.to_string(), sound.volume, sound.looping))
        .collect()
}

#[test]
fn the_menu_loop_fades_in_and_toggles_off() {
    let mut app = app();
    run(&mut app, 30);
    assert_eq!(loops(&mut app), vec![("music/city".to_string(), 0.5, true)]);
    run_command_line(app.world_mut(), "music.volume 0.5").unwrap();
    run(&mut app, 1);
    assert_eq!(loops(&mut app)[0].1, 0.25);
    run_command_line(app.world_mut(), "music.toggle").unwrap();
    run(&mut app, 1);
    assert_eq!(loops(&mut app)[0].1, 0.0);
    run_command_line(app.world_mut(), "assert.music menu").unwrap();
    assert!(run_command_line(app.world_mut(), "assert.music boss").is_err());
}
