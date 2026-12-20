# monsters: how a monster is drawn and animated (built)

Rules: `modules/retreat_module_monsters/src/animate` (pure, tested) and `src/looks`. The
behaviour (notice, chase, wind-up, swing, recover, return) is the module docs in `include/retreat_module_monsters/module.hpp`.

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
| base (whole body) | idle; walk, run or `walk_back` (backing away) by ground speed, rate = ground speed / the clip's authored speed, both gaits in one phase; the attack from the wind-up's first tick through the recovery; notice while noticing; a flinch standing; death, held | `Monster::mode`, velocity, `Health` |
| head (the hit clip's mask) | the flinch over a gait, and over the attack's recovery | a drop of `Health` |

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

## Ranged kinds (2026-12-04, the cave spider; `src/shots`)

A kind with `MonsterKind::ranged` (`MonsterRanged { keep_distance, back_speed, projectile }`)
attacks from a distance. Everything is data on the kind, because the design has 48 attacks:

- **The reach is still `MonsterAttack::reach`** (how far its attack lands, melee or ranged), so the
  behaviour rule needed no second range: inside it the monster winds up where it stands.
- **It keeps its distance.** A target nearer than `keep_distance` makes it back straight away
  (`Mode::Back`, the pure `backing_away_to`: a short goal past `keep_distance` with a metre to
  spare, found again every tick) at `back_speed`, facing the target, on the `walk_back` clip
  (`MonsterClips::walk_back`; without one the gait falls back to walk or run). A wind-up already
  begun is never cut.
- **The aim is committed.** Through the wind-up and the release a ranged monster does not turn
  (`decide` gives `face: None`), so the projectile goes where the player saw it aim: the wind-up is
  the telegraph and stepping aside is the counter-play.
- **The projectile leaves at the clip's release time** (the wind-up's end, the project's hit rule),
  spawned where the game is decided by `shots::release_projectile` as a contract `Projectile`
  (`ProjectileSource::Monster`, the kind's `ProjectileLook`) with a `NetPose`, named
  `spit_<monster>_<swing number>`, so remote clients receive it as an entity of its own and
  `shots::dress_monster_projectiles` gives it the kind's colour and glow. It flies in
  `GameplaySystems::Act` through the shared `retreat_combat_kit::fly_projectiles`: it stops at the
  first body, hurts it only where the game is decided and only if the monster may, and **a wall
  stops it**.
- **The muzzle is data** (`MonsterProjectile`: `muzzle_forward` / `muzzle_side` / `muzzle_height`,
  `launch_pitch_degrees` / `launch_yaw_degrees`, speed, radius, flight, colour, glow), because a
  headless server runs no animation and cannot read the socket off the model: the game measures the
  socket at the release frame when it exports the clips and passes it here (`shots::muzzle` turns it
  into a world place and direction with the monster's yaw; the monster's left is `-right`).
- `assert.monster_release <spot> <ticks>` proves on the server that the glob left exactly that many
  ticks after the wind-up began; `assert.monster_projectiles <spot> <count>` counts the globs this
  machine has (so a client can prove it received one).

## Committed strikes (2026-12-05, the Hollow Miner; `src/brain`)

A melee kind with `MonsterKind::strike` (`MonsterStrike { forward, side, radius }`; never together
with `ranged`) hits a spot in front of it instead of an arc: the design's "strikes forward tile".

- **The aim is committed** like a ranged kind's (`Senses::commit_aim`): it faces the target in the
  wind-up's first tick and does not turn again until the hit has landed, so the raised weapon tells
  the player where it will come down and stepping aside is the counter-play.
- **The hit sweeps one ball** of `radius` from the body's middle to the spot `forward` metres ahead
  and `side` metres to its left (the pure `swing_shape`), through the combat kit's lag-compensated
  `swing_hits`: what stands in the weapon's path or on the spot is hit (a raised guard blocks it), a
  player a metre aside is not, and a wall between stops it.
- **The spot is data from the clip**: where the attack clip puts the weapon's tip at its hit frame
  (the game measures it at export, as for a ranged kind's muzzle), so the damage lands where the
  pickaxe is seen to strike. The wind-up still starts at `MonsterAttack::reach`.
- A kind without `strike` swings its arc exactly as before.

## Area attacks (2026-12-06, the Crystal Crawler; `src/burst`)

A kind with `MonsterKind::area` (`MonsterArea { radius, cooldown_seconds, telegraph, fragments }`;
never with `ranged` or `strike`) bursts around itself: the design's Crystal Burst.

- **When:** it winds up when a living player is within `MonsterAttack::reach` (keep it below the
  radius: the validation refuses a reach beyond it). Its aim is committed like a strike's. After a
  burst it waits `cooldown_seconds` (counted from the burst, `Brain::cooldown`, where the game is
  decided); in reach meanwhile it stands facing the player (`Mode::Chase`, `Senses::cooling`), out
  of reach it closes in as usual.
- **The hit** lands in the tick the wind-up ends (the attack clip's hit time, like every attack):
  every combatant it may harm whose middle is within `radius` of its feet on the ground plane (the
  pure `in_burst`) takes `MonsterAttack::damage`, unless a ray from its middle to that middle meets
  a body that is not a combatant first (a wall; combatants never shield each other). Players are
  judged where they are at that tick, so leaving the circle during the wind-up is safe. A raised
  guard facing the monster blocks it like any hit from there. `assert.monster_release` proves the
  tick (and `assert.monster_bite` when it hurt someone).
- **The telegraph** (render only, every machine, from the shared mode): while it winds up three
  level `DiscVisual`s lie 3 cm above its feet: the circle (`telegraph.opacity`), its rim
  (`telegraph.rim` wide, more solid) and a disc growing to the rim as the attack clip nears its hit
  time (`attack_phase_progress`). They go when the wind-up ends. `assert.monster_telegraph <spot>
  <shown|gone>`.
- **Fragments** (render only, every machine, from the shared `swings`, the first sight silent; nothing
  sent): `fragments.count` glowing balls leave the socket's release point (`from_*`, measured from the
  clip like a muzzle) in an even ring (the first straight ahead), tilted up by `pitch_degrees`, fly
  `flight` metres at `speed` and go. `assert.monster_fragments <spot> <count>`. A client does not show
  the melee swing sparks for an area kind.

## Specials on a marked spot (2026-12-06, the Ironclaw Mole; `src/special`)

A kind with `MonsterKind::specials` (a list of `MonsterSpecial`, opt-in; one entry until 2026-12-07, see
"Several specials" below) has a slower attack besides its
usual one: the design's Burrowing Ambush, built from parts the next mini-bosses' Cave-In and Crushing
Leap reuse as data.

- **Start** (pure `decide`, `Senses::special`): its target between `min_range` and `max_range`
  (`min_range` at least the attack's reach, so in reach it uses its usual attack) and its cooldown
  over. It turns to the target and enters `Mode::Special`; the server marks the target's feet in that
  tick (`MonsterMark`, shared) and never moves the mark, so the player can read it and leave.
- **Relocation** (`MonsterRelocate`, optional, seconds from the start): `Intangible` from
  `intangible_from` (casts and hits ignore it), teleported to the mark at `move_at`, solid again at
  `intangible_until` and at the latest at the hit. `assert.monster_intangible <spot> <yes|no>`,
  `assert.monster_relocated <spot> <ticks>` (where the game is decided: moved exactly `<ticks>` after
  the start, onto the mark).
- **Hit** at `hit_seconds` after the start, the server's own tick (`hit_seconds` must equal the
  special clips' hit time, validated): every combatant within `radius` of the mark on the ground plane
  takes `damage`, unless a wall stands between (the area burst's rule). `assert.monster_release` proves
  the tick. Then `Mode::SpecialRecover` for `recover_seconds`, and the next special waits a cooldown
  picked between `cooldown_seconds`' two numbers from the monster's name and special count
  (`special_cooldown_seconds`).
- **Telegraph** (render only, every machine, from the shared mode and mark): a circle of the hit's
  radius, its rim and `cracks` cracks from the middle that grow to the rim as the hit nears
  (`mark_cracks`), from the start to the hit. `assert.monster_mark <spot> <shown|gone>`.
- **Clips** (`MonsterClips::specials[i]`, `MonsterSpecialClips`): parts that each start at a time of the
  special's clock (`burrow` at 0, `emerge` at 1.6 s); a part that ends before the next starts holds
  its last frame (the hidden pose). The clock starts at the mode's first tick on every machine. A hit
  meanwhile flinches the head only after the hit time, like the attack.
- **Sounds** (`MonsterSounds::specials[i]`, `MonsterSpecialSounds`): `start` on the first tick seen in
  `Mode::Special` (id `specials + 1`) and `hit` when `specials` rises (the first damage tick).
- **Committed swing** (`MonsterAttack::commit_aim`): an arc swing may commit its aim at the wind-up's
  first tick like a strike, so a slow claw is dodged by stepping round it.

### Several spots and falling rocks (2026-12-07, the Lost Foreman's Cave-In)

- **Spots** (`MonsterSpecial::spots`, `MonsterSpecialSpots { max_marked, extra_per_mark, spacing }`;
  never with `relocate`): at the start the server marks the feet of the target and of up to
  `max_marked - 1` other living players in its area within `max_range` (nearest first, pure
  `marked_players`). Only these marks are shared (`MonsterMark`, a list). Every machine derives
  `extra_per_mark` more spots per mark on the line from the monster's feet through the mark
  (beyond, before, two beyond, ... `spacing` apart; pure `special_spots`), since the monster stands
  still through the special. Extras on that line mean a side-step always leaves every circle
  (`escape_distance`, tested: within 2 m for the foreman's numbers). At most `MAX_SPECIAL_SPOTS` (12)
  in all, validated.
- **Hit:** at `hit_seconds` everyone within `radius` of any spot is hurt **once** (the first circle
  that reaches it with no wall between; `burst::area_hits`, shared with the area burst).
- **Boulders and the impact** (`MonsterMarkTelegraph::rockfall`, `MonsterRockfall { from_seconds,
  height, rocks, size, color, rest_seconds, dust_seconds, dust_color, dust_opacity }`, render only;
  reworked 2026-12-07 after the orchestrator's review: small pebbles did not read as a cave-in):
  from `from_seconds` (shortly before the hit) `rocks` boulders per spot, each a tilted block about
  `size` across with a smaller block fused to it, fall from `height` (out of view, through the
  ceiling) with a quickening fall and land on the spot at the hit (pure `falling_rocks`, inside the
  circle, slightly staggered). From the hit the circle, rim and cracks go; a dust disc grows out past
  the circle and fades over `dust_seconds` (`impact_dust`) while debris flies out and lands
  (`impact_debris`); the boulders lie `rest_seconds`, then everything goes. The spots are remembered
  on each machine after the shared marks go at the hit, and the impact follows that machine's own
  special clock. Parts are named `mark_<i>_circle`, `_rim`, `_crack_<n>`, `_rock_<n>`, `_dust`;
  `assert.monster_marks`, `assert.monster_rocks` (main boulder blocks, falling or lying) and
  `assert.monster_dust <spot> <count>` count them on this machine.
- **Strike cue** (`MonsterSpecialSounds::cue`, `cue_seconds`): a sound at a time of the
  special's clock (the pick strikes the ground), heard once per special, the first sight silent.

### Several specials and their shapes (2026-12-07, the Crystal Behemoth)

- **Several specials:** `MonsterKind::specials` lists them in priority order, each with its own clips
  (`MonsterClips::specials`, same count, validated) and sounds (`MonsterSounds::specials`, by index).
  Pure `pick_special`: none while `Brain::special_gap` is left (`MonsterKind::special_gap_seconds`
  after the last special's last damage), else the first whose own cooldown is over and whose band
  holds the target. The shared `Monster::special` (u32) says which runs or ran last, so every machine
  plays its clips, telegraph and sounds. `monsters.special_cooldown <spot> <index> <seconds>` (where
  the game is decided) sets one special's cooldown, so a check chooses the next;
  `assert.monster_special <spot> <index>` on any machine.
- **Aim** (`MonsterSpecial::aim`, `MonsterSpecialAim`): `Feet` (the marks above), `Ahead { distance }`
  (one spot that far ahead of the feet towards the target, locked at the start), `Itself` (its own
  feet). `spots` and `relocate` need `Feet`.
- **Area** (`MonsterSpecial::area`, `MonsterSpecialArea`): `Circles` (above); `Box { length, width }`
  (a rectangle centred on the one `Ahead` spot along the monster-to-spot line, pure `in_special_box`,
  hit once at `hit_seconds` from the monster's middle, so a wall between shields; drawn with the
  engine's `GroundRectVisual`: a fill counted by `assert.monster_marks`, four rim strips, a fill
  growing from the monster's side to the far edge by the hit, then a short bright flash);
  `Shockwave(MonsterShockwave { speed, width, clear_height, color, opacity })` (a ring growing from
  the spot from the hit to `radius`; pure `shockwave_front`, `shockwave_reaches`: hurt once when the
  band, `width` behind the front, passes under the feet while they are at most `clear_height` above
  the ground, so a jump at the right moment clears it; a wall between the spot and the target
  shields; standing beyond `radius` is safe. Before the hit its circle of `radius` is drawn, after it
  the ring, `assert.monster_shockwave <spot> <shown|gone>`). No dodge immunity exists in the game: a
  dash only moves.
- **Stagger** (`MonsterSpecial::stagger_seconds`): circle spots hit one after another, nearest the
  monster first (pure `spots_in_order`, `spot_hit_seconds`); each spot's telegraph runs to its own
  hit. `MonsterSpecial::last_hit_seconds` (the last spot's hit, or the shockwave reaching its radius)
  must fall inside the recovery (validated); the shared marks last until then.
- **Crystals** (`MonsterMarkTelegraph::crystals`, `MonsterCrystals { count, height, width,
  rise_seconds, rest_seconds, color, glow }`, render only): at each spot's hit a cluster of `count` glowing,
  pointed, faceted shards (`CrystalVisual`, 2026-12-07: boxes read as flat-topped slabs; the middle
  one tallest at `height`, the others shorter, leaning outward at their own angles in a tight ring)
  burst up from below the ground (fast start, full height at `rise_seconds`), stand `rest_seconds`,
  then go (pure `rising_crystals`). `assert.monster_crystals <spot> <count>` counts them.
- **Releases:** `Brain::releases` holds every damage tick of the special (each staggered spot, and for
  a shockwave the hit and each tick it reached someone); `assert.monster_releases <spot> <ticks...>`
  checks the whole list where the game is decided.
- **Effects after the marks go** use this machine's own clock (the animator's special clock, then frame
  time) until `special_drawn_until`; a monster without an animator (no model) draws nothing after its
  marks go.

## Sweeps (2026-12-07, the Lost Foreman's Pickaxe Cleave; `src/brain`)

A melee kind with `MonsterKind::sweep` (`MonsterSweep { from_degrees, to_degrees, reach }`; never with
`ranged`, `strike` or `area`; `MonsterAttack::reach` at most `sweep.reach`) hits the arc its weapon's
tip sweeps in the clip: bearings from the front, + to its left, from where the swing starts to where
it ends, out to the tip. The aim is committed at the wind-up's first tick. At the hit the pure
`swing_shape` casts the combat kit's `ArcCast` centred between the two bearings (`MonsterSweep::aim`),
as wide as they are apart, with a 0.3 m ball (`SWEEP_BALL_RADIUS`) out to the tip less the ball, one
ray every 12 degrees or less. A side-step out of the arc or a step back beyond the tip dodges it; a
wall stops it.

## Glow curves (2026-12-06, the Crystal Crawler; `src/looks`)

`MonsterModel::glow` (`MonsterGlow`, `None`: materials keep their own glow): each clip may carry a
curve, one value per frame (`fps`) from -1 to 1 (0 the material's own glow, 1 full, -1 dark). The
curves of the clips the whole body shows (the animator's base layer, or a pose) are mixed by weight
(pure `glow_curve_value`; a clip without a curve counts 0); `full_materials` get `1 + v *
(full_factor - 1)` for a positive value and `1 + v` below 0, `dark_materials` only the dark half
(eyes that go out in death but never flare). Written as the engine's `MaterialGlow` on the monster,
every machine, render only. `assert.monster_glow <spot> <material> <min> <max>`.
`MonsterGlow::own_curves` (`MonsterMaterialCurves`, 2026-12-07, the Crystal Behemoth: its crystals,
gem and eyes each brighten their own way) gives a material curves of its own, mixed the same way and
following the whole curve (`MonsterGlow::own_factors`).

## Sounds (2026-12-03, the giant rat; `src/sounds`)

2026-12-08: `notice` (resting to fighting) and `death` (alive to dead, needs `death_seconds` above 0)
were added, both silent by default. `Fighting` (`src/fighting`) and `MonsterKind::boss_music`
tell the `music` module about fights.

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
then gone), `assert.monster_mode <spot> <idle|notice|chase|back|windup|recover|special|special_recover|return>`,
`assert.monster_release <spot> <ticks>` and `assert.monster_projectiles <spot> <count>` (ranged
kinds, above), `assert.monster_telegraph`, `assert.monster_fragments`, `assert.monster_glow` (area
kinds and glow curves, above), `assert.monster_mark`, `assert.monster_intangible`,
`assert.monster_relocated`, `assert.monster_releases`, `assert.monster_crystals`,
`assert.monster_shockwave`, `assert.monster_special`, `monsters.special_cooldown` (specials, above).

Animation runs in `Update` (per frame, render only). A test harness that runs ticks without frames
(Dungeon-Crawler's `NetHarness`) steps a `MonsterAnimator` itself from the client's replicated state.

Not built: turning smoothly (the body turns with its look at once), a body that lies along the
ground (the engine's character capsule stands upright), hit reactions by direction.
