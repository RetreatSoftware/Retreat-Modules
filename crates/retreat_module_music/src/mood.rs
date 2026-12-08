//! The pure rules: which mood is playing, and how loud each loop is while it fades.

/// What the music is for. Ordered by urgency inside a dungeon: `Dungeon < Combat < Boss`.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, PartialOrd, Ord)]
pub enum MusicMood {
    /// This machine has no character yet (login and character screens).
    #[default]
    Menu,
    /// In a safe area.
    Safe,
    /// In a dangerous area with nothing fighting nearby.
    Dungeon,
    /// A monster is fighting nearby.
    Combat,
    /// A boss or mini-boss is fighting nearby.
    Boss,
}

impl MusicMood {
    pub const ALL: [MusicMood; 5] = [
        MusicMood::Menu,
        MusicMood::Safe,
        MusicMood::Dungeon,
        MusicMood::Combat,
        MusicMood::Boss,
    ];

    /// Its name in commands.
    pub fn word(self) -> &'static str {
        match self {
            MusicMood::Menu => "menu",
            MusicMood::Safe => "safe",
            MusicMood::Dungeon => "dungeon",
            MusicMood::Combat => "combat",
            MusicMood::Boss => "boss",
        }
    }
}

/// What this machine's player is in the middle of, this tick.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Situation {
    NoCharacter,
    SafeArea,
    /// A dangerous area; `fight` is the most urgent fight nearby (`Some(true)`: a boss).
    Danger {
        fight: Option<bool>,
    },
}

/// The mood now and for how many ticks a more urgent one has been over.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct MoodState {
    pub mood: MusicMood,
    pub calm_ticks: u32,
}

/// The next tick's mood. A more urgent mood starts at once; a calmer one inside a dungeon only
/// after `hold_ticks` without the urgent one, so a monster that drops its target for a moment does
/// not restart the music. Leaving the dungeon changes it at once. Pure.
pub fn next_mood(before: MoodState, situation: Situation, hold_ticks: u32) -> MoodState {
    let settled = |mood| MoodState {
        mood,
        calm_ticks: 0,
    };
    let wanted = match situation {
        Situation::NoCharacter => return settled(MusicMood::Menu),
        Situation::SafeArea => return settled(MusicMood::Safe),
        Situation::Danger { fight: None } => MusicMood::Dungeon,
        Situation::Danger { fight: Some(false) } => MusicMood::Combat,
        Situation::Danger { fight: Some(true) } => MusicMood::Boss,
    };
    let in_a_fight = before.mood >= MusicMood::Combat;
    if !in_a_fight || wanted >= before.mood || before.calm_ticks + 1 >= hold_ticks {
        return settled(wanted);
    }
    MoodState {
        mood: before.mood,
        calm_ticks: before.calm_ticks + 1,
    }
}

/// One tick of a fade: `level` (0 silent to 1 full) moves towards `target` by `step`. Pure.
pub fn fade_towards(level: f32, target: f32, step: f32) -> f32 {
    if level < target {
        (level + step).min(target)
    } else {
        (level - step).max(target)
    }
}
