// Music (Dungeon-Crawler, 2026-12-08): looping music and ambience that follow this machine's player. Local only
// (nothing synced, nothing hashed); a server without a player stays on the menu mood.
//
// - Mood (pure next_mood): menu without a character, safe in a safe area, otherwise dungeon, combat while a monster
//   with the contract's Fighting is within MusicConfig::combat_radius, boss when that monster's fight is a boss fight.
// - Loops. MusicConfig names one music cue per mood and an ambience cue for safe and for dangerous areas (none:
//   silent). A loop is an entity `music/<file stem>` or `ambience/<file stem>` with the engine's SoundPlayback. Two
//   moods naming the same file keep it playing. Changes crossfade over MusicConfig::fade_seconds.
// - The loops are effects, not the engine's SoundKind::Music, because the engine stops the old music when new music
//   starts, which would make a crossfade impossible.
//
// Commands: `music.toggle` (key M), `music.volume <0..1>` (music and ambience together),
// `assert.music <menu|safe|dungeon|combat|boss>`.
#pragma once

#include "retreat_engine_api/app.hpp"
#include "retreat_module_music/config.hpp"
#include "retreat_module_music/mood.hpp"

namespace retreat::modules_music {

// The mood now and the player's volume for it (a resource).
struct MusicState {
    MoodState mood{};
    // 0 to 1, over every cue's own volume.
    float volume = 1.0F;
    // Off silences the loops without forgetting the volume.
    bool enabled = true;
    [[nodiscard]] bool operator==(const MusicState&) const = default;
};

void install_music(engine_api::App& app);

}  // namespace retreat::modules_music
