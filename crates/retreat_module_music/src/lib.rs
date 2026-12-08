//! Music (Dungeon-Crawler, 2026-12-08): looping music and ambience that follow this machine's
//! player. Local only (nothing synced, nothing hashed); a server without a player stays on the
//! menu mood.
//!
//! - **Mood** (pure [`next_mood`]): menu without a character, safe in a safe area, otherwise
//!   dungeon, combat while a monster with the contract's `Fighting` is within
//!   [`MusicConfig::combat_radius`], boss when that monster's fight is a boss fight.
//! - **Loops.** [`MusicConfig`] names one music cue per mood and an ambience cue for safe and for
//!   dangerous areas (`None`: silent). A loop is an entity `music/<file stem>` or
//!   `ambience/<file stem>` with the contract's `SoundPlayback`. Two moods naming the same file keep
//!   it playing. Changes crossfade over [`MusicConfig::fade_seconds`].
//! - The loops are *effects*, not the engine's `SoundKind::Music`, because the engine stops the old
//!   music when new music starts, which would make a crossfade impossible.
//!
//! Commands: `music.toggle` (key M), `music.volume <0..1>` (music and ambience together),
//! `assert.music <menu|safe|dungeon|combat|boss>`.

mod loops;
mod mood;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppInputExt, CommandArgs, CommandOutcome, CommandResult, InputAction, InputKey,
    NetReplaying,
};
use retreat_gameplay_api::{GameplaySystems, SoundCue, add_gameplay_contract, validate_cues};

pub use mood::{MoodState, MusicMood, Situation, fade_towards, next_mood};

/// The game's loops and numbers. Insert before adding the plugin.
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct MusicConfig {
    pub menu: Option<SoundCue>,
    pub safe: Option<SoundCue>,
    pub dungeon: Option<SoundCue>,
    pub combat: Option<SoundCue>,
    pub boss: Option<SoundCue>,
    /// Under the music in safe areas.
    pub safe_ambience: Option<SoundCue>,
    /// Under the music in dangerous areas (fights included).
    pub dungeon_ambience: Option<SoundCue>,
    /// A fighting monster this near (metres) is this player's fight.
    pub combat_radius: f32,
    /// How long a fight's music outlives the fight.
    pub hold_seconds: f32,
    /// How long a loop takes to fade fully in or out.
    pub fade_seconds: f32,
}

impl Default for MusicConfig {
    fn default() -> Self {
        Self {
            menu: None,
            safe: None,
            dungeon: None,
            combat: None,
            boss: None,
            safe_ambience: None,
            dungeon_ambience: None,
            combat_radius: 25.0,
            hold_seconds: 5.0,
            fade_seconds: 2.0,
        }
    }
}

impl MusicConfig {
    /// The music of `mood`.
    pub fn music(&self, mood: MusicMood) -> Option<&SoundCue> {
        match mood {
            MusicMood::Menu => self.menu.as_ref(),
            MusicMood::Safe => self.safe.as_ref(),
            MusicMood::Dungeon => self.dungeon.as_ref(),
            MusicMood::Combat => self.combat.as_ref(),
            MusicMood::Boss => self.boss.as_ref(),
        }
    }

    /// The ambience of `mood`.
    pub fn ambience(&self, mood: MusicMood) -> Option<&SoundCue> {
        match mood {
            MusicMood::Menu => None,
            MusicMood::Safe => self.safe_ambience.as_ref(),
            MusicMood::Dungeon | MusicMood::Combat | MusicMood::Boss => {
                self.dungeon_ambience.as_ref()
            }
        }
    }
}

/// The mood now and the player's volume for it.
#[derive(Resource, Debug, Clone, Copy, PartialEq)]
pub struct MusicState {
    pub mood: MoodState,
    /// 0 to 1, over every cue's own volume.
    pub volume: f32,
    /// Off silences the loops without forgetting the volume.
    pub enabled: bool,
}

impl Default for MusicState {
    fn default() -> Self {
        Self {
            mood: MoodState::default(),
            volume: 1.0,
            enabled: true,
        }
    }
}

/// Adds the music.
pub struct MusicModulePlugin;

impl Plugin for MusicModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<MusicConfig>()
            .init_resource::<MusicState>()
            .init_resource::<NetReplaying>();
        let config = app.world().resource::<MusicConfig>();
        let cues = [
            &config.menu,
            &config.safe,
            &config.dungeon,
            &config.combat,
            &config.boss,
            &config.safe_ambience,
            &config.dungeon_ambience,
        ];
        if let Err(problem) = validate_cues(cues) {
            panic!("invalid MusicConfig: {problem}");
        }
        app.register_command("music.toggle", "music.toggle", toggle_command)
            .register_command("music.volume", "music.volume <0..1>", volume_command)
            .register_command(
                "assert.music",
                "assert.music <menu|safe|dungeon|combat|boss>",
                assert_music_command,
            )
            .register_action(InputAction {
                id: "music_toggle",
                command_line: "music.toggle",
                default_keys: &[InputKey::M],
            })
            .add_systems(
                FixedUpdate,
                loops::play_music.after(GameplaySystems::Respawned),
            );
    }
}

fn toggle_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let mut state = world.resource_mut::<MusicState>();
    state.enabled = !state.enabled;
    Ok(CommandOutcome::Continue)
}

fn volume_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let volume: f32 = args.parse(0, "volume")?;
    if !(0.0..=1.0).contains(&volume) {
        return Err(args.failure(format!("the volume must be from 0 to 1, got {volume}")));
    }
    world.resource_mut::<MusicState>().volume = volume;
    Ok(CommandOutcome::Continue)
}

fn assert_music_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let word: String = args.parse(0, "mood")?;
    let words = MusicMood::ALL.map(MusicMood::word);
    if !words.contains(&word.as_str()) {
        return Err(args.failure(format!(
            "`{word}` is not a mood; one of {}",
            words.join(", ")
        )));
    }
    let mood = world.resource::<MusicState>().mood.mood;
    if mood.word() != word {
        return Err(args.failure(format!("the music is `{}`, not `{word}`", mood.word())));
    }
    Ok(CommandOutcome::Continue)
}
