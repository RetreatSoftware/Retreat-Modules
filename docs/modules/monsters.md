# monsters: how a monster is drawn and animated (built)

Rules: `crates/retreat_module_monsters/src/animate.rs` (pure, tested) and `src/looks.rs`. The
behaviour (notice, chase, wind-up, swing, recover, return) is the module docs in `src/lib.rs`.

## A model per kind (2026-12-03, the giant rat)

`MonsterKind::model` gives a kind its own `MonsterModel`; without one it uses the shared
`MonstersConfig::model` (Dungeon-Crawler: a tinted fox), and without both a plain capsule.
`MonsterKind::size` gives a kind its own body (capsule, hit shape, where the model stands, where its
drop falls); without one the contract's `CharacterSize` (a player's). One size source per kind.

A `MonsterModel` names its file, scale, the turn that points its front to -Z, an optional separate
clip file bound by joint name (the engine's `AnimationSetup::clips_from`), its bone masks and
`MonsterClips`: idle; walk and run with their authored speeds; the attack with its hit time; the hit
flinch with the mask it plays on while moving; notice; death. A missing clip is simply not played.
`tinted` colors the model by its kind and red during the wind-up (the fox); a skinned model with
an attack clip keeps its own colors (decided 2026-12-03: the red tint colored the rat's skin; the
bite's crouch and open jaw are the telegraph).

## Which clip plays (every machine, from shared state)

| Layer | What plays | From |
|---|---|---|
| base (whole body) | idle; walk or run by ground speed, rate = ground speed / the clip's authored speed, both gaits in one phase; the attack from the wind-up's first tick through the recovery; notice while noticing; a flinch standing; death, held | `Monster::mode`, velocity, `Health` |
| head (the hit clip's mask) | the flinch over walk or run, and over the attack's recovery | a drop of `Health` |

- **The attack's hit time lands at the end of the wind-up**, where the server applies the damage
  (the project rule: every hit at its clip's hit time). The clip starts in the frame its wind-up
  starts and plays at rate = hit time / wind-up seconds (1 for the rat: wind-up 0.5 s = the bite's
  hit time). A game sets the wind-up from the clip's hit time (Dungeon-Crawler reads it from the
  clip file's json). `assert.monster_bite <spot> <ticks>` proves on the server that the hit came
  exactly that many ticks after the wind-up began, not one tick before.
- A flinch never cuts the attack short (decided 2026-12-03 after hand play: the rat chains bites, so a
  flinch dropped during the whole attack hid almost every hit). Hurt in the attack's **recovery** (at
  or after its hit time, `attack_phase`), the flinch plays on the head over the attack, which plays on.
  Hurt in the **wind-up**, nothing shows then (the telegraph stays clean); the flinch waits
  (`MonsterAnimator::flinch_waiting`) and plays on the head the tick the attack passes its hit time.
  A new wind-up ends a head flinch still playing.
- Moving ends a whole-body notice or flinch (no sliding).
- **Hit flash** (2026-12-04, the user's request): any monster whose `Health` drops (with or without a
  model) is given the engine's `HitFlash` (flat red 0.1 s, white 0.1 s, then its own look), on every machine.
- Crossfade of every change: the model's `crossfade_seconds` (the rat: 0.15 s).
- Clip times are the module's own clock (the virtual frame time), so a script's pictures are the
  same every run.

## Behaviour the clips needed (2026-12-03)

- `Mode::Notice`: from rest, a monster that sees a player stands facing it for its kind's
  `notice_seconds` (the rat: its 0.6 s notice clip) before the chase; 0 chases at once (the old
  behaviour).
- `MonsterKind::return_speed`: walking home after a chase (the rat: its walk clip's 1.5 m/s); `None`
  keeps the chase speed.
- `MonsterKind::death_seconds`: the dead body stays that long (still, `Intangible`, not counted by
  `assert.monsters_seen`) while its death clip plays on every machine, then goes as before; 0 goes
  at once.

Remote clients need nothing new on the wire: the mode (with `Notice`), health and velocity were
already shared.

## Sounds (2026-12-03, the giant rat; `src/sounds.rs`)

A kind's `MonsterKind::sounds` (`MonsterSounds`, all silent by default: the foxes are unchanged).
Every machine plays them from the shared `Monster` it receives, once per id
(`monster_<what>/<entity name>/<count>`), the first sight silent, a rewound count never heard again
(pure `monster_sounds`):

- `bite_windup`: the attack's telegraph, on the first tick seen in `Mode::Windup`, under the number
  of the swing it leads to (`swings + 1`). Keep the file within the wind-up.
- `bite`: when `swings` rises, the tick the server applies the damage (the wind-up's end). Two cues
  rather than one file timed to the clip, so the snap stays on the damage tick whatever a kind's
  wind-up is, and a late first sight never hears a telegraph half over.
- `hurt`: when `hurts` rises: a hit that took points without killing (blocked, empty and killing
  hits do not count; `life::reward_deaths`, where the game is decided). The impact stays the health
  module's hit sound and the death its death sound: this is the creature's cry on top.
- `idle` (variants): when `chitters` rises. Where the game is decided `count_chitters` counts the
  ticks a living monster stays `Idle` or `Return` (`chitters_while`; noticing, chasing and attacking
  start the count again) and raises it after `chitter_gap_ticks` (75% to 125% of
  `idle_every_seconds`, from an FNV hash of its name and count, so neighbours are not in step); the
  variant is `chitter_variant` of the same name and count, alike on every machine. Heard within
  `idle_reach` metres (the others reach the engine's default 50 m).

Sounds play in `FixedUpdate` after `GameplaySystems::Respawned`, skipped during replays (monsters are
never predicted); on a client at the remote view's time, like their looks.

## Commands

`monsters.pose <spot|all> <clip|off> [seconds]` (one clip alone at a time, a close-up),
`monsters.freeze <spot|all> <on|off>` (the pose holds for a picture), `assert.monster_clip <spot>
<base|head> <clip|nothing>` (on this machine; the strongest clip of the layer, so a change shows only
once its crossfade is past half, about 5 ticks), `assert.monster_bite <spot> <ticks>` (where the game
is decided), `assert.monster_body <spot> <shown|gone>` (a dying body is still drawn on this machine,
then gone), `assert.monster_mode <spot> <idle|notice|chase|windup|recover|return>`.

Animation runs in `Update` (per frame, render only). A test harness that runs ticks without frames
(Dungeon-Crawler's `NetHarness`) steps a `MonsterAnimator` itself from the client's replicated state.

Not built: turning smoothly (the body turns with its look at once), a body that lies along the
ground (the engine's character capsule stands upright), hit reactions by direction.
