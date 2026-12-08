//! Who is fighting right now, as this machine sees it (for music and other mood effects).

use bevy::prelude::*;

/// On a monster that is fighting (it noticed someone, chases or attacks). **Local, never synced:**
/// each machine derives it from the monster state it already receives, so it needs nothing on the
/// wire and changes no `state.hash`. Written by the `monsters` module, read by `music`.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct Fighting {
    /// Fighting it is a boss fight (the game's data says which kinds).
    pub boss_music: bool,
}
