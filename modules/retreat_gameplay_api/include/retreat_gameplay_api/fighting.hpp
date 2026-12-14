// Who is fighting right now, as this machine sees it (port of `fighting.rs`; for music and other mood effects).
#pragma once

namespace retreat::gameplay_api {

// On a monster that is fighting (it noticed someone, chases or attacks). Local, never synced: each machine derives it
// from the monster state it already receives. Written by the `monsters` module, read by `music`.
struct Fighting {
    // Fighting it is a boss fight (the game's data says which kinds).
    bool boss_music = false;
};

}  // namespace retreat::gameplay_api
