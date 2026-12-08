//! Monsters (crawler plan phase 3; decided with the user: monsters respawn at different rates per
//! type, loot replenishes, killing monsters gives experience). Everything a monster does is
//! decided where the game is decided; clients only see it.
//!
//! **Data.** The game's [`MonstersConfig::kinds`] (placeholder kinds in the testbed): health, speed,
//! how near it notices players, how far from home it chases (leash), its attack (damage, reach,
//! arc, wind-up, recovery), respawn time, experience, loot table and item level, looks. The map
//! says where they live: the contract's `MonsterSpots` (spot name, kind, place).
//!
//! **Life.** Each spot has one monster at a time: an upright character body `monster_<spot>_<n>`
//! (numbered per life; a removed body keeps its name for the engine's rollback window) with the
//! contract's `Health`, `CombatFaction::Monster`, `LookAngles` and the engine's `NetServerDriven`
//! (clients never predict it), plus [`Monster`] (shared: kind, spot, what it is doing). On its
//! `CombatantDied` (`GameplaySystems::Rewards`): the kind's experience is split among the
//! players who hurt it, by the damage each dealt (decided with the user 2026-11-28; the pure
//! [`split_xp`]; damage counts from its last return home); the loot table is rolled
//! at the kind's item level into a ground pile `loot_drop_<spot>_<n>` (contract `LootPile`, taken
//! by the `world_loot` module), which goes when empty or after [`MonstersConfig::drop_seconds`];
//! the body is removed and the spot waits the kind's respawn time.
//!
//! **Behaviour** (pure [`decide`] per tick, then movement): `Idle` at home; it notices the nearest
//! living player within its notice radius in the same area and **chases** it along a path on the
//! map's navigation grid (the engine's `NavGrid`, built once per area from the fixed boxes; a
//! straight line when no path is found). In reach it **winds up** (shared, so players see the
//! telegraph and can dodge or block), then swings an arc that hurts what it touches (the combat
//! kit's swing, judged by health: guards block it) and **recovers**. Beyond its leash, or with no
//! one to chase, it **returns** home and is healed on arrival.
//!
//! **Strength** (GDD section 3: a gate's rank sets its monsters' strength): a monster's health,
//! damage and experience are its kind's times [`tier_strength`] of the area its spot is in
//! ([`MonstersConfig::strength_per_tier`]; 1 by default: no change).
//!
//! **Bosses and resets** (GDD section 3): a kind flagged [`MonsterKind::boss`] writes the contract's
//! `BossDefeated` when it dies and its spot waits until the dungeon is reset. On the contract's
//! `DungeonReset` (`GameplaySystems::Drops`) every monster of that area leaves, its drops go, and
//! every spot there (the boss's too) has a fresh monster in the next tick, unless the area is in the
//! contract's `ClosedDungeons` (a dungeon with no gate open: nothing spawns there until it opens).
//!
//! Commands (scripts and tests): `monsters.kill_all`, `monsters.respawn_now` (every waiting spot
//! now), `assert.monsters <alive>`, `assert.monsters_seen <count>` (on any machine, clients too), `assert.monster_alive <spot>`, `assert.monster_dead <spot>`,
//! `assert.monster_mode <spot> <idle|notice|chase|back|windup|recover|return>`; looks:
//! `monsters.pose`, `monsters.freeze`, `assert.monster_clip`, `assert.monster_body` and the bite's
//! timing `assert.monster_bite` (`docs/modules/monsters.md`).
//!
//! **Ranged kinds** (`shots.rs`, 2026-12-04, the cave spider): a kind with [`MonsterKind::ranged`]
//! keeps its distance (nearer than its `keep_distance` it backs away without turning,
//! [`Mode::Back`], at its own speed and with its own clip), commits its aim when the wind-up
//! begins (it does not turn through it) and, in the tick the wind-up ends, throws a
//! [`MonsterProjectile`] from the muzzle its attack clip's release frame puts its socket at,
//! instead of swinging. The glob is the contract's `Projectile` flown by the combat kit, so walls
//! stop it and the first body it touches takes the damage (a raised guard blocks it).
//!
//! **Committed strikes** (2026-12-05, the Hollow Miner): a melee kind with [`MonsterKind::strike`]
//! commits its aim when the wind-up begins, like a ranged kind, and at the wind-up's end sweeps one
//! ball from its body to the spot its weapon's tip lands on ([`MonsterStrike`]) instead of its arc,
//! so stepping aside during the telegraph dodges it.
//!
//! **Looks** (`animate.rs`, `looks.rs`, 2026-12-03): a kind may have its own model and body size
//! ([`MonsterKind::model`], [`MonsterKind::size`]); its clips play by the pure animator from shared
//! state (idle, walk/run by speed, the attack timed so its hit time lands at the wind-up's end,
//! notice, a flinch, death); any monster that loses health flashes red then white (`HitFlash`). A kind may stand noticing before a chase
//! ([`MonsterKind::notice_seconds`]), walk home ([`MonsterKind::return_speed`]) and keep its body
//! while its death clip plays ([`MonsterKind::death_seconds`]).
//!
//! **Sounds** (`sounds.rs`, 2026-12-03): a kind may have its own [`MonsterKind::sounds`] (all
//! silent by default): the bite's telegraph at the wind-up's start and its snap at the hit, a hurt
//! cry on a hit that does not kill, idle chitters now and then while idle or walking home, heard
//! only nearby. Every machine hears them from the shared [`Monster`] counts (`swings`, `hurts`,
//! `chitters`).
//!
//! **Area kinds** (`burst.rs`, 2026-12-06, the Crystal Crawler): a kind with [`MonsterKind::area`]
//! winds up when a player is within its reach and, in the tick the wind-up ends, hurts every
//! combatant within its radius of its feet that no wall shields ([`MonsterArea`]), then waits its
//! cooldown (standing, facing its target) before the next. While it winds up every machine draws a
//! ground telegraph of that radius; at the hit a ring of fragments flies from its socket. A model
//! may drive glowing materials from its clips' glow curves ([`MonsterModel::glow`], the engine's
//! `MaterialGlow`). Asserts `assert.monster_telegraph`, `assert.monster_fragments`,
//! `assert.monster_glow`; the burst's tick is `assert.monster_release` (and `assert.monster_bite`
//! when it hurt someone).
//!
//! **Specials on marked spots** (`special.rs`, 2026-12-06 the Ironclaw Mole, 2026-12-07 the Lost
//! Foreman's Cave-In): a kind with [`MonsterKind::specials`] has more attacks between two ranges:
//! the server locks marks at its start ([`MonsterMark`]: one on the target, or with
//! [`MonsterSpecial::spots`] up to `max_marked` players in range plus extra spots derived on every
//! machine from the marks and its feet), every machine draws a cracked-ground telegraph per spot
//! (and falling rocks with [`MonsterMarkTelegraph::rockfall`]), and at the hit everyone on a spot
//! is hurt once (walls shield). **Sweeps** (2026-12-07, the Pickaxe Cleave): a kind with
//! [`MonsterKind::sweep`] commits its aim and hits an asymmetric arc between two bearings out to its
//! weapon's tip ([`MonsterSweep`]).

mod animate;
mod brain;
mod burst;
mod commands;
mod fighting;
mod life;
mod looks;
mod shots;
mod sounds;
mod special;

use bevy::prelude::*;
use retreat_engine_api::{AppCommandExt, AppNetStateExt, BoneMask, NetState, VisualEffects};
use retreat_engine_api::{SOUND_FULL_VOLUME_DISTANCE, SoundEvents};
use retreat_gameplay_api::{
    CharacterSize, GameplaySystems, SoundCue, add_gameplay_contract, validate_cues,
};
use serde::{Deserialize, Serialize};

pub use animate::{
    MonsterAction, MonsterAnimInput, MonsterAnimator, MonsterGaitChoice, MonsterLayer,
    MonsterLayerClip, MonsterTarget, attack_phase_progress, attack_rate, gait_for,
};
pub use brain::{
    Decision, Mode, Senses, SpecialSenses, SwingShape, decide, pick_special, swing_shape,
};
pub use burst::{BurstFragment, MonsterTelegraphOf, fragment_flights, in_burst};
pub use fighting::is_fighting;
pub use life::{DROP_STREAM, drop_stream_key, split_xp};
pub use looks::{monster_drawn_here, monster_glow};
pub use shots::{muzzle, projectile_name};
pub use sounds::{
    MonsterSound, MonsterSoundMemory, chitter_gap_ticks, chitter_variant, chitters_while,
    monster_sounds,
};
pub use special::{
    CrackPiece, MonsterCrystal, MonsterDust, MonsterMark, MonsterMarkCircle, MonsterMarkOf,
    MonsterRock, MonsterShockwaveRing, RockPiece, escape_distance, falling_rocks, in_special_box,
    mark_cracks, marked_players, rising_crystals, shockwave_front, shockwave_reaches,
    special_box_yaw, special_cooldown_seconds, special_drawn_until, special_marks, special_spots,
    spot_hit_seconds, spots_in_order,
};

/// A kind's own sounds (game data; rules in `src/sounds.rs`). The default is silent: a kind
/// without sounds behaves as before.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSounds {
    /// The attack's telegraph, from the wind-up's first tick (keep it within the wind-up).
    pub bite_windup: Option<SoundCue>,
    /// The attack landing: the tick the server applies its damage (the end of the wind-up).
    pub bite: Option<SoundCue>,
    /// A hit that took points without killing.
    pub hurt: Option<SoundCue>,
    /// The alert cry: it was resting (or walking home) and now fights.
    pub notice: Option<SoundCue>,
    /// Its own death cry, on top of the health module's death sound.
    pub death: Option<SoundCue>,
    /// The sounds of each special, in the order of [`MonsterKind::specials`] (empty: silent
    /// specials; at most one entry per special).
    pub specials: Vec<MonsterSpecialSounds>,
    /// Idle chitters (one variant per chitter; empty: none), now and then while idle or walking
    /// home.
    pub idle: Vec<SoundCue>,
    /// Seconds between chitters on average (75% to 125%).
    pub idle_every_seconds: f32,
    /// Metres within which a chitter is heard (above the engine's full-volume distance).
    pub idle_reach: f32,
}

impl Default for MonsterSounds {
    fn default() -> Self {
        Self {
            bite_windup: None,
            bite: None,
            hurt: None,
            notice: None,
            death: None,
            specials: Vec::new(),
            idle: Vec::new(),
            idle_every_seconds: 8.0,
            idle_reach: 15.0,
        }
    }
}

/// The sounds of one special (game data; all silent by default). Rules in `src/sounds.rs`.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct MonsterSpecialSounds {
    /// The special's start (the mole digging in), from its first tick: heard far, it warns of a
    /// dangerous attack outside the camera's view.
    pub start: Option<SoundCue>,
    /// The special landing: the tick the server applies its (first) damage (the mole erupting).
    pub hit: Option<SoundCue>,
    /// A cue inside the special, `cue_seconds` after its start on this machine's clock (the
    /// foreman's pick striking the ground and the rocks starting to fall, 2026-12-07).
    pub cue: Option<SoundCue>,
    pub cue_seconds: f32,
}

impl MonsterSpecialSounds {
    /// Every problem of the sounds (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        for (field, cue) in [
            ("start", &self.start),
            ("hit", &self.hit),
            ("cue", &self.cue),
        ] {
            if let Err(problem) = validate_cues([cue]) {
                problems.push(format!("{owner}.{field}: {problem}"));
            }
        }
        if self.cue.is_some() && !(self.cue_seconds.is_finite() && self.cue_seconds > 0.0) {
            problems.push(format!(
                "{owner}.cue_seconds must be more than 0 with a cue, got {}",
                self.cue_seconds
            ));
        }
        problems
    }
}

impl MonsterSounds {
    /// Every problem of the sounds (empty when valid), naming `owner` and the field.
    pub fn problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        for (field, cue) in [
            ("bite_windup", &self.bite_windup),
            ("bite", &self.bite),
            ("hurt", &self.hurt),
            ("notice", &self.notice),
            ("death", &self.death),
        ] {
            if let Err(problem) = validate_cues([cue]) {
                problems.push(format!("{owner}: sounds.{field}: {problem}"));
            }
        }
        for (index, special) in self.specials.iter().enumerate() {
            problems.extend(special.problems(&format!("{owner}: sounds.specials[{index}]")));
        }
        for (index, cue) in self.idle.iter().enumerate() {
            if let Err(problem) = cue.validate() {
                problems.push(format!("{owner}: sounds.idle[{index}]: {problem}"));
            }
        }
        if !self.idle.is_empty() {
            if !(self.idle_every_seconds.is_finite() && self.idle_every_seconds > 0.0) {
                problems.push(format!(
                    "{owner}: sounds.idle_every_seconds must be more than 0, got {}",
                    self.idle_every_seconds
                ));
            }
            if !(self.idle_reach.is_finite() && self.idle_reach > SOUND_FULL_VOLUME_DISTANCE) {
                problems.push(format!(
                    "{owner}: sounds.idle_reach must be more than {SOUND_FULL_VOLUME_DISTANCE} m, got {}",
                    self.idle_reach
                ));
            }
        }
        problems
    }
}

/// A monster's attack (game data).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterAttack {
    pub damage: u32,
    pub reach: f32,
    pub arc_degrees: f32,
    /// The telegraph before the swing lands.
    pub windup_seconds: f32,
    /// Standing still after a swing.
    pub recover_seconds: f32,
    /// It does not turn through the wind-up or at the hit: the direction it faced when the wind-up
    /// began is where the swing goes (the design's "lock direction before execution"; 2026-12-06,
    /// the Ironclaw Mole's Claw Swipe). Ranged, strike and area kinds always commit.
    pub commit_aim: bool,
}

/// What leaves a ranged monster's socket at its attack's hit time (game data; the cave spider's
/// venom glob, 2026-12-04). One source: every number is measured from the rig and the attack clip
/// and carried in the clips' contract (`hit_socket_release` in `<monster>_animations.json`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterProjectile {
    /// Where it leaves, in the monster's own frame at the release frame: metres in front of its
    /// body's middle, to its left, and above its feet.
    pub muzzle_forward: f32,
    pub muzzle_side: f32,
    pub muzzle_height: f32,
    /// Degrees the launch direction points above the horizontal at the release.
    pub launch_pitch_degrees: f32,
    /// Degrees the launch direction points off the monster's front, to its left.
    pub launch_yaw_degrees: f32,
    /// Metres per second (slow enough to be seen and dodged).
    pub speed: f32,
    pub radius: f32,
    /// Metres it flies before it falls short (at least the attack's reach).
    pub flight: f32,
    /// Colour (sRGB) and glow of the glob and of the splash where it ends.
    pub color: [f32; 3],
    pub glow: f32,
}

impl MonsterProjectile {
    /// Every problem of the projectile's data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str, reach: f32) -> Vec<String> {
        let mut problems = Vec::new();
        for (field, value) in [
            ("speed", self.speed),
            ("radius", self.radius),
            ("flight", self.flight),
            ("glow", self.glow),
        ] {
            if !(value.is_finite() && value > 0.0) {
                problems.push(format!(
                    "{owner}: projectile.{field} must be more than 0, got {value}"
                ));
            }
        }
        for (field, value) in [
            ("muzzle_forward", self.muzzle_forward),
            ("muzzle_side", self.muzzle_side),
            ("muzzle_height", self.muzzle_height),
            ("launch_pitch_degrees", self.launch_pitch_degrees),
            ("launch_yaw_degrees", self.launch_yaw_degrees),
        ] {
            if !value.is_finite() {
                problems.push(format!("{owner}: projectile.{field} must be a number"));
            }
        }
        if self.flight.is_finite() && self.flight < reach {
            problems.push(format!(
                "{owner}: projectile.flight {} is shorter than the attack's reach {reach}",
                self.flight
            ));
        }
        problems
    }
}

/// A ranged kind's own rules (game data, `None`: it fights in melee as before). Its attack reaches
/// as far as [`MonsterAttack::reach`]; at the end of the wind-up a [`MonsterProjectile`] leaves its
/// socket instead of a swing, along the aim it took when the wind-up began (the aim is committed:
/// the monster does not turn through the wind-up, so a player can read it and step aside).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterRanged {
    /// Metres: a player nearer than this makes it back away without turning (its `walk_back` clip)
    /// instead of attacking.
    pub keep_distance: f32,
    /// Metres per second while backing away (its `walk_back` clip's authored speed).
    pub back_speed: f32,
    pub projectile: MonsterProjectile,
}

impl MonsterRanged {
    /// Every problem of the ranged data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str, reach: f32) -> Vec<String> {
        let mut problems = Vec::new();
        for (field, value) in [
            ("keep_distance", self.keep_distance),
            ("back_speed", self.back_speed),
        ] {
            if !(value.is_finite() && value > 0.0) {
                problems.push(format!(
                    "{owner}: ranged.{field} must be more than 0, got {value}"
                ));
            }
        }
        if self.keep_distance.is_finite() && reach.is_finite() && self.keep_distance >= reach {
            problems.push(format!(
                "{owner}: ranged.keep_distance {} must be below the attack's reach {reach}, or it never attacks",
                self.keep_distance
            ));
        }
        problems.extend(self.projectile.problems(owner, reach));
        problems
    }
}

/// A melee kind's committed strike on a spot in front of it (game data, `None`: it swings its
/// [`MonsterAttack::arc_degrees`] arc at whatever it faces when the wind-up ends; 2026-12-05, the
/// Hollow Miner's Pickaxe Swing, "strikes forward tile"). The aim is committed when the wind-up
/// begins (it does not turn through it), and at the hit one ball of `radius` is swept from its body
/// to the spot `forward` metres ahead and `side` metres to its left, so a player who steps aside
/// during the wind-up is not hit and a wall between stops it. One source: the spot is where the
/// attack clip puts its weapon's tip at the hit frame (the game measures it at export, like a
/// ranged kind's muzzle).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterStrike {
    /// Metres in front of the body's middle.
    pub forward: f32,
    /// Metres to its left (negative: to its right).
    pub side: f32,
    /// Metres: the half width of the struck area (the "tile").
    pub radius: f32,
}

impl MonsterStrike {
    /// Every problem of the strike data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        for (field, value) in [("forward", self.forward), ("radius", self.radius)] {
            if !(value.is_finite() && value > 0.0) {
                problems.push(format!(
                    "{owner}: strike.{field} must be more than 0, got {value}"
                ));
            }
        }
        if !self.side.is_finite() {
            problems.push(format!("{owner}: strike.side must be a number"));
        }
        problems
    }

    /// The horizontal direction from the body to the struck spot and its distance, for a body
    /// facing `forward` (unit, horizontal) with `left` its left (pure).
    pub fn aim(&self, forward: Vec3, left: Vec3) -> (Vec3, f32) {
        let offset = forward * self.forward + left * self.side;
        let distance = offset.length();
        (offset / distance, distance)
    }
}

/// Radius (metres) of the balls a [`MonsterSweep`] sweeps: their outer edge reaches the tip.
pub const SWEEP_BALL_RADIUS: f32 = 0.3;

/// A melee kind's committed sweep across a frontal arc (game data, `None`: the plain arc swing;
/// 2026-12-07, the Lost Foreman's Pickaxe Cleave, "wide frontal swing"). The arc is the one its
/// weapon's tip sweeps in the attack clip: from `from_degrees` to `to_degrees` (bearings off its
/// front, to its left positive; the arc need not be centred on the front), out to `reach` metres
/// from the body's middle (the tip's distance). The aim is committed when the wind-up begins; at the
/// hit (the wind-up's end) balls of [`SWEEP_BALL_RADIUS`] are swept from the body's middle across
/// the arc, their outer edge at the tip, through the combat kit's `swing_hits`: a player beyond the
/// tip (a step back) or past the arc's side the sweep never reaches (a side-step) is not hit, and a
/// wall between stops a ball. One source: the bearings and the reach are measured from the clip at
/// export (Dungeon-Crawler: `cleave_arc` in the clips' json).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterSweep {
    pub from_degrees: f32,
    pub to_degrees: f32,
    pub reach: f32,
}

impl MonsterSweep {
    /// Every problem of the sweep data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        if !(self.reach.is_finite() && self.reach > SWEEP_BALL_RADIUS) {
            problems.push(format!(
                "{owner}: sweep.reach must be more than the ball radius {SWEEP_BALL_RADIUS}, got {}",
                self.reach
            ));
        }
        let arc = self.from_degrees - self.to_degrees;
        if !(self.from_degrees.is_finite() && self.to_degrees.is_finite() && arc > 0.0)
            || arc > 360.0
        {
            problems.push(format!(
                "{owner}: sweep needs from_degrees above to_degrees, at most 360 apart, got {} and {}",
                self.from_degrees, self.to_degrees
            ));
        }
        problems
    }

    /// The arc's middle as a horizontal direction for a body facing `forward` (unit, horizontal)
    /// with `left` its left, and the arc's width in degrees (pure).
    pub fn aim(&self, forward: Vec3, left: Vec3) -> (Vec3, f32) {
        let middle = ((self.from_degrees + self.to_degrees) / 2.0).to_radians();
        let direction = forward * middle.cos() + left * middle.sin();
        (direction, self.from_degrees - self.to_degrees)
    }
}

/// The ground circle every client sees while an area attack winds up (render only; a full disc, its
/// rim and a disc growing from the middle to the rim as the hit time comes).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterTelegraph {
    /// Colour (sRGB) of the disc, its rim and the growing disc.
    pub color: [f32; 3],
    /// Opacity of the full disc (the rim is drawn more solid, the growing disc in between).
    pub opacity: f32,
    /// Metres: the rim's width inside the radius.
    pub rim: f32,
}

/// What flies out of an area attack at its hit (render only, derived on every machine from the
/// shared swing count: nothing is sent). A ring of `count` small glowing balls leaves the point the
/// attack clip's release frame puts its socket at (one source: `hit_socket_release` in the clips'
/// contract, like a ranged kind's muzzle) and flies outward to about the attack's radius.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterFragments {
    /// Where they leave, in the monster's own frame at the release frame: metres in front of its
    /// body's middle, to its left, and above its feet.
    pub from_forward: f32,
    pub from_side: f32,
    pub from_height: f32,
    pub count: u32,
    /// Metres per second, outward, and degrees above the horizontal.
    pub speed: f32,
    pub pitch_degrees: f32,
    pub radius: f32,
    /// Metres each flies before it goes.
    pub flight: f32,
    pub color: [f32; 3],
    pub glow: f32,
}

/// An area attack around the monster (game data, `None`: its attack is a swing, a strike or a
/// shot; 2026-12-06, the Crystal Crawler's Crystal Burst). At the end of the wind-up (the attack
/// clip's hit time) every combatant whose middle is within `radius` (on the ground plane) of the
/// monster's feet takes [`MonsterAttack::damage`], unless a wall (any body that is not a combatant)
/// stands between the monster's middle and its middle. It winds up when a player is within
/// [`MonsterAttack::reach`] (keep it below `radius`, so the player it saw is inside when it
/// starts), and waits `cooldown_seconds` from one burst to the next, standing and facing its
/// target meanwhile. A player who leaves the circle during the wind-up is safe; the telegraph says
/// where the circle is.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterArea {
    pub radius: f32,
    pub cooldown_seconds: f32,
    pub telegraph: MonsterTelegraph,
    pub fragments: MonsterFragments,
}

impl MonsterArea {
    /// Every problem of the area data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str, reach: f32) -> Vec<String> {
        let mut problems = Vec::new();
        let fragments = &self.fragments;
        for (field, value) in [
            ("radius", self.radius),
            ("telegraph.opacity", self.telegraph.opacity),
            ("telegraph.rim", self.telegraph.rim),
            ("fragments.speed", fragments.speed),
            ("fragments.radius", fragments.radius),
            ("fragments.flight", fragments.flight),
            ("fragments.glow", fragments.glow),
        ] {
            if !(value.is_finite() && value > 0.0) {
                problems.push(format!(
                    "{owner}: area.{field} must be more than 0, got {value}"
                ));
            }
        }
        if !(self.cooldown_seconds.is_finite() && self.cooldown_seconds >= 0.0) {
            problems.push(format!(
                "{owner}: area.cooldown_seconds must be 0 or more, got {}",
                self.cooldown_seconds
            ));
        }
        if self.telegraph.opacity > 1.0 {
            problems.push(format!(
                "{owner}: area.telegraph.opacity must be at most 1, got {}",
                self.telegraph.opacity
            ));
        }
        if self.telegraph.rim >= self.radius {
            problems.push(format!(
                "{owner}: area.telegraph.rim {} must be narrower than the radius {}",
                self.telegraph.rim, self.radius
            ));
        }
        if fragments.count == 0 {
            problems.push(format!("{owner}: area.fragments.count must be at least 1"));
        }
        for (field, value) in [
            ("fragments.from_forward", fragments.from_forward),
            ("fragments.from_side", fragments.from_side),
            ("fragments.from_height", fragments.from_height),
            ("fragments.pitch_degrees", fragments.pitch_degrees),
        ] {
            if !value.is_finite() {
                problems.push(format!("{owner}: area.{field} must be a number"));
            }
        }
        if reach.is_finite() && self.radius.is_finite() && reach > self.radius {
            problems.push(format!(
                "{owner}: attack.reach {reach} is beyond area.radius {}: it would wind up at a \
                 player its burst cannot reach",
                self.radius
            ));
        }
        problems
    }
}

/// How the marked spot of a special looks on every client while it comes (render only): a
/// circle of the hit's radius, its rim, and cracks running out from the middle that grow to the
/// rim as the hit nears (the design's "cracked ground telegraph"; 2026-12-06, the Ironclaw Mole).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterMarkTelegraph {
    /// Colour (sRGB) and opacity of the circle (the rim is drawn more solid).
    pub color: [f32; 3],
    pub opacity: f32,
    /// Metres: the rim's width inside the radius.
    pub rim: f32,
    /// How many cracks run out from the middle (0: none).
    pub cracks: u32,
    /// Colour (sRGB) and glow of the cracks (glowing, so they read in a dark cave).
    pub crack_color: [f32; 3],
    pub crack_glow: f32,
    /// Metres: a crack's width.
    pub crack_width: f32,
    /// Rocks seen falling onto each spot before the hit (`None`: none; 2026-12-07, the Lost
    /// Foreman's Cave-In).
    pub rockfall: Option<MonsterRockfall>,
    /// Crystals rising out of each spot at its hit (`None`: none; 2026-12-07, the Crystal
    /// Behemoth's Crystal Eruption).
    pub crystals: Option<MonsterCrystals>,
}

/// Crystals bursting out of the ground on a spot at its hit (render only, every machine, from the
/// special's own clock; 2026-12-07, the Crystal Behemoth's Crystal Eruption, "crystals emerge from
/// marked tiles"). At the spot's hit `count` glowing prisms (a tall one in the middle, the others
/// round it leaning out) rise from below the floor to `height` metres within `rise_seconds`
/// (fast first), stand `rest_seconds`, then go (not a lasting hazard). Pure rule:
/// `special::rising_crystals`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterCrystals {
    pub count: u32,
    pub height: f32,
    /// Metres across the middle prism (the others are smaller).
    pub width: f32,
    pub rise_seconds: f32,
    pub rest_seconds: f32,
    /// Colour (sRGB) and glow of the prisms.
    pub color: [f32; 3],
    pub glow: f32,
}

impl MonsterCrystals {
    /// Seconds after a spot's hit until its crystals are gone.
    pub fn after_hit_seconds(&self) -> f32 {
        self.rise_seconds + self.rest_seconds
    }
}

/// Where a special's spots lie, locked at its start (2026-12-07; game data).
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum MonsterSpecialAim {
    /// The target's feet (with [`MonsterSpecial::spots`] also the nearest other players' feet in
    /// range): the mole, the foreman, the Behemoth's Crystal Eruption.
    Feet,
    /// One spot `distance` metres ahead of the monster's feet, towards its target: the middle of a
    /// frontal area (the Behemoth's Double Slam).
    Ahead { distance: f32 },
    /// The monster's own feet: a shockwave round it (the Behemoth's Resonance).
    Itself,
}

/// What a special's hit covers (2026-12-07; game data). Every shape hurts a combatant at most once
/// per special and never through a wall.
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum MonsterSpecialArea {
    /// A circle of [`MonsterSpecial::radius`] round every spot (the mole, the foreman, the
    /// eruption).
    Circles,
    /// A rectangle centred on the one spot, `length` metres along the line from the monster's feet
    /// through the spot and `width` across (the Double Slam's frontal area); `radius` is unused.
    Box { length: f32, width: f32 },
    /// A ring growing from the spot from the hit out to [`MonsterSpecial::radius`] (Resonance).
    Shockwave(MonsterShockwave),
}

/// A ring that grows out of a special's spot from its hit (2026-12-07, the Crystal Behemoth's
/// Resonance). Its front moves `speed` metres a second; whoever its band (`width` metres behind the
/// front) passes over is hurt once, **unless** a wall stands between the spot and them or their feet
/// are more than `clear_height` above the spot's ground then (they jumped it). It goes when its
/// front reaches the special's radius. Drawn on every machine as a level ring of `color` at
/// `opacity`, fading as it travels (pure `special::shockwave_front`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterShockwave {
    pub speed: f32,
    pub width: f32,
    pub clear_height: f32,
    pub color: [f32; 3],
    pub opacity: f32,
}

impl MonsterShockwave {
    /// Seconds the front takes from the spot to `radius`.
    pub fn travel_seconds(&self, radius: f32) -> f32 {
        radius / self.speed
    }
}

/// Boulders falling onto every spot of a special (render only, every machine, from the special's own
/// clock; 2026-12-07, the Lost Foreman's Cave-In; after the orchestrator's review, "rocks fall on the
/// marked tiles" must read as a cave-in, not pebbles). From `from_seconds` after the start (shortly
/// before the hit) `rocks` boulders per spot drop from `height` metres above it (out of view,
/// through the ceiling) with a quickening fall and land on the spot at the hit; each is a chunk
/// about `size` metres across (a main block and a smaller one fused to it, tilted). At the hit a
/// dust burst grows out of every spot and debris flies off it for `dust_seconds`; the boulders lie
/// `rest_seconds`, then everything goes (not a lasting hazard). Pure rules: `special::falling_rocks`,
/// `special::impact_dust`, `special::impact_debris`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterRockfall {
    pub from_seconds: f32,
    pub height: f32,
    pub rocks: u32,
    pub size: f32,
    /// Colour (sRGB) of the boulders and the debris.
    pub color: [f32; 3],
    /// Seconds the boulders lie on the spot after the hit before they go.
    pub rest_seconds: f32,
    /// Seconds the dust burst and the debris last after the hit; the dust's colour (sRGB) and its
    /// opacity at the hit (it fades to nothing).
    pub dust_seconds: f32,
    pub dust_color: [f32; 3],
    pub dust_opacity: f32,
}

impl MonsterRockfall {
    /// Seconds after the hit until nothing of the rockfall is drawn any more.
    pub fn after_hit_seconds(&self) -> f32 {
        self.rest_seconds.max(self.dust_seconds)
    }
}

/// The most spots one special may mark (a guard: every spot is a telegraph on every client).
pub const MAX_SPECIAL_SPOTS: u32 = 12;

/// A special that marks several spots (game data, `None`: one mark on the target's feet; 2026-12-07,
/// the Lost Foreman's Cave-In, "rocks fall on marked tiles"). At the start the server marks the feet
/// of up to `max_marked` living players within `max_range` in the monster's area (the nearest
/// first; the target is always among them), and every machine adds `extra_per_mark` spots on the
/// line from the monster through each mark, alternately beyond it and before it, `spacing` metres
/// apart (pure `special::special_spots`). The extras lie along that line, so a step to the side
/// always leaves them: never more than can be dodged. Only the marks are shared; the extras are
/// derived from them and the monster's place (it stands still through the special).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterSpecialSpots {
    pub max_marked: u32,
    pub extra_per_mark: u32,
    pub spacing: f32,
}

/// A special that takes the monster somewhere else (game data; 2026-12-06, the Ironclaw Mole's
/// burrow). Times are seconds from the special's start. At `move_at` the server puts the monster
/// at the marked spot (a teleport: it is out of sight then, under the ground); from
/// `intangible_from` to `intangible_until` nothing can hit it and bodies pass through it (the
/// engine's `Intangible`), the time it is hidden.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterRelocate {
    pub move_at: f32,
    pub intangible_from: f32,
    pub intangible_until: f32,
}

/// A kind's second attack, a special on a marked spot (game data, `None`: one attack; 2026-12-06,
/// the Ironclaw Mole's Burrowing Ambush, built from reusable parts for the other mini-bosses'
/// marked attacks). When its target is between `min_range` and `max_range` away and its cooldown
/// is over, it starts: the server **marks the target's feet** (locked: it never follows the player
/// after), every client draws the [`MonsterMarkTelegraph`] there until the hit, an optional
/// [`MonsterRelocate`] moves it to the mark, and **at `hit_seconds` after the start** (the special
/// clips' hit time, decided at the server's tick) every combatant whose middle is within `radius`
/// of the mark on the ground plane takes `damage`, unless a wall stands between the mark's middle
/// and its middle. Then it stands `recover_seconds` and waits a cooldown between
/// `cooldown_seconds[0]` and `[1]` (picked per use from its name and count, alike on every run).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterSpecial {
    pub damage: u32,
    pub min_range: f32,
    pub max_range: f32,
    pub hit_seconds: f32,
    pub recover_seconds: f32,
    pub cooldown_seconds: [f32; 2],
    /// Metres around the mark that the hit reaches.
    pub radius: f32,
    pub telegraph: MonsterMarkTelegraph,
    pub relocate: Option<MonsterRelocate>,
    /// Several marked spots (`None`: one, on the target's feet).
    pub spots: Option<MonsterSpecialSpots>,
    /// Where the spots lie (2026-12-07).
    pub aim: MonsterSpecialAim,
    /// What the hit covers (2026-12-07).
    pub area: MonsterSpecialArea,
    /// Seconds between the hits of one spot and the next, nearest the monster first (0: every spot
    /// at `hit_seconds`; 2026-12-07, the eruption's crystals coming one after another). The last
    /// spot's hit must lie within the recovery.
    pub stagger_seconds: f32,
}

impl MonsterSpecial {
    /// How many spots it may hit at most (its marks and their extras).
    pub fn most_spots(&self) -> u32 {
        match (self.aim, &self.spots) {
            (MonsterSpecialAim::Feet, Some(spots)) => spots.max_marked * (1 + spots.extra_per_mark),
            _ => 1,
        }
    }

    /// Seconds from the start to its last damage: the last spot's staggered hit, or the
    /// shockwave reaching its radius.
    pub fn last_hit_seconds(&self) -> f32 {
        let staggered =
            self.hit_seconds + self.stagger_seconds * self.most_spots().saturating_sub(1) as f32;
        match self.area {
            MonsterSpecialArea::Shockwave(wave) => {
                staggered.max(self.hit_seconds + wave.travel_seconds(self.radius))
            }
            _ => staggered,
        }
    }

    /// The problems of its aim, area, stagger and crystals (part of [`MonsterSpecial::problems`]).
    fn shape_problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        match self.aim {
            MonsterSpecialAim::Ahead { distance } if !(distance.is_finite() && distance > 0.0) => {
                problems.push(format!(
                    "{owner}: special.aim Ahead needs a distance above 0, got {distance}"
                ));
            }
            MonsterSpecialAim::Feet => {}
            _ => {
                if self.spots.is_some() || self.relocate.is_some() {
                    problems.push(format!(
                        "{owner}: special.spots and special.relocate need aim Feet (they follow \
                         players' marks), got {:?}",
                        self.aim
                    ));
                }
            }
        }
        match self.area {
            MonsterSpecialArea::Box { length, width } => {
                let sized = [length, width]
                    .iter()
                    .all(|value| value.is_finite() && *value > 0.0);
                if !sized {
                    problems.push(format!(
                        "{owner}: special.area Box needs a length and a width above 0, got \
                         {length} x {width}"
                    ));
                }
                if self.most_spots() != 1 || !matches!(self.aim, MonsterSpecialAim::Ahead { .. }) {
                    problems.push(format!(
                        "{owner}: special.area Box lies on one spot ahead: use aim Ahead and no \
                         spots"
                    ));
                }
            }
            MonsterSpecialArea::Shockwave(wave) => {
                let numbers = [wave.speed, wave.width, wave.opacity];
                let positive = numbers
                    .iter()
                    .all(|value| value.is_finite() && *value > 0.0);
                if !positive
                    || wave.opacity > 1.0
                    || !(wave.clear_height.is_finite() && wave.clear_height >= 0.0)
                {
                    problems.push(format!(
                        "{owner}: special.area Shockwave needs a speed, a width and an opacity \
                         (up to 1) above 0 and a clear height of 0 or more, got {wave:?}"
                    ));
                }
                if self.most_spots() != 1 {
                    problems.push(format!(
                        "{owner}: special.area Shockwave grows from one spot: no spots"
                    ));
                }
            }
            MonsterSpecialArea::Circles => {}
        }
        if !(self.stagger_seconds.is_finite() && self.stagger_seconds >= 0.0) {
            problems.push(format!(
                "{owner}: special.stagger_seconds must be 0 or more, got {}",
                self.stagger_seconds
            ));
        }
        let last = self.last_hit_seconds();
        if last > self.hit_seconds + self.recover_seconds + 1e-4 {
            problems.push(format!(
                "{owner}: its last damage at {last} s comes after the recovery ends at {} s: \
                 lengthen recover_seconds or shorten the stagger or the shockwave",
                self.hit_seconds + self.recover_seconds
            ));
        }
        if let Some(crystals) = &self.telegraph.crystals {
            let numbers = [
                crystals.height,
                crystals.width,
                crystals.rise_seconds,
                crystals.glow,
            ];
            let positive = numbers
                .iter()
                .all(|value| value.is_finite() && *value > 0.0);
            if crystals.count == 0
                || !positive
                || !(crystals.rest_seconds.is_finite() && crystals.rest_seconds >= 0.0)
            {
                problems.push(format!(
                    "{owner}: special.telegraph.crystals needs at least one crystal, a height, a \
                     width, rise seconds and a glow above 0 and rest seconds of 0 or more, got \
                     {crystals:?}"
                ));
            }
        }
        problems
    }

    /// Every problem of the special's data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str, reach: f32) -> Vec<String> {
        let mut problems = Vec::new();
        let telegraph = &self.telegraph;
        let boxed = matches!(self.area, MonsterSpecialArea::Box { .. });
        // A box's size is its own; its `radius` is unused.
        let radius = if boxed { 1.0 } else { self.radius };
        for (field, value) in [
            ("max_range", self.max_range),
            ("hit_seconds", self.hit_seconds),
            ("radius", radius),
            ("telegraph.opacity", telegraph.opacity),
            ("telegraph.rim", telegraph.rim),
        ] {
            if !(value.is_finite() && value > 0.0) {
                problems.push(format!(
                    "{owner}: special.{field} must be more than 0, got {value}"
                ));
            }
        }
        for (field, value) in [
            ("min_range", self.min_range),
            ("recover_seconds", self.recover_seconds),
            ("cooldown_seconds[0]", self.cooldown_seconds[0]),
            ("telegraph.crack_glow", telegraph.crack_glow),
        ] {
            if !(value.is_finite() && value >= 0.0) {
                problems.push(format!(
                    "{owner}: special.{field} must be 0 or more, got {value}"
                ));
            }
        }
        if !(self.cooldown_seconds[1].is_finite()
            && self.cooldown_seconds[1] >= self.cooldown_seconds[0])
        {
            problems.push(format!(
                "{owner}: special.cooldown_seconds must be [low, high] with high >= low, got {:?}",
                self.cooldown_seconds
            ));
        }
        if self.min_range >= self.max_range {
            problems.push(format!(
                "{owner}: special.min_range {} must be below max_range {}",
                self.min_range, self.max_range
            ));
        }
        if self.min_range < reach {
            problems.push(format!(
                "{owner}: special.min_range {} is inside the basic attack's reach {reach}: in \
                 reach it swings, so start the special farther out",
                self.min_range
            ));
        }
        let narrowest = match self.area {
            MonsterSpecialArea::Box { length, width } => length.min(width) / 2.0,
            _ => self.radius,
        };
        if telegraph.opacity > 1.0 || telegraph.rim >= narrowest {
            problems.push(format!(
                "{owner}: special.telegraph needs an opacity up to 1 and a rim narrower than the \
                 area ({narrowest} m), got {telegraph:?}",
            ));
        }
        problems.extend(self.shape_problems(owner));
        if telegraph.cracks > 0
            && !(telegraph.crack_width.is_finite() && telegraph.crack_width > 0.0)
        {
            problems.push(format!(
                "{owner}: special.telegraph.crack_width must be more than 0 with cracks, got {}",
                telegraph.crack_width
            ));
        }
        if let Some(spots) = &self.spots {
            let total = spots.max_marked * (1 + spots.extra_per_mark);
            if spots.max_marked == 0 || total > MAX_SPECIAL_SPOTS {
                problems.push(format!(
                    "{owner}: special.spots needs 1 to {MAX_SPECIAL_SPOTS} spots in all \
                     (max_marked x (1 + extra_per_mark)), got {spots:?}"
                ));
            }
            if spots.extra_per_mark > 0 && !(spots.spacing.is_finite() && spots.spacing > 0.0) {
                problems.push(format!(
                    "{owner}: special.spots.spacing must be more than 0 with extra spots, got {}",
                    spots.spacing
                ));
            }
            if self.relocate.is_some() {
                problems.push(format!(
                    "{owner}: special has `spots` and `relocate`: it cannot move to several marks"
                ));
            }
        }
        if let Some(rocks) = &telegraph.rockfall {
            let ordered = rocks.from_seconds >= 0.0 && rocks.from_seconds < self.hit_seconds;
            let sized = rocks.height > 0.0 && rocks.size > 0.0 && rocks.rocks > 0;
            let after = [rocks.rest_seconds, rocks.dust_seconds, rocks.dust_opacity];
            let after_ok = after.iter().all(|value| value.is_finite() && *value >= 0.0)
                && rocks.dust_opacity <= 1.0;
            let finite = rocks.height.is_finite() && rocks.size.is_finite();
            if !(ordered && sized && after_ok && finite) {
                problems.push(format!(
                    "{owner}: special.telegraph.rockfall needs 0 <= from_seconds < hit_seconds {}, \
                     a height, a size, at least one rock, rest and dust seconds >= 0 and a \
                     dust opacity in 0..=1, got {rocks:?}",
                    self.hit_seconds
                ));
            }
        }
        if let Some(relocate) = &self.relocate {
            let times = [
                relocate.move_at,
                relocate.intangible_from,
                relocate.intangible_until,
            ];
            let ordered = relocate.intangible_from <= relocate.move_at
                && relocate.move_at <= relocate.intangible_until
                && relocate.intangible_until <= self.hit_seconds;
            if times.iter().any(|time| !(time.is_finite() && *time >= 0.0)) || !ordered {
                problems.push(format!(
                    "{owner}: special.relocate needs 0 <= intangible_from <= move_at <= \
                     intangible_until <= hit_seconds {} (it moves while nothing can hit it, and is \
                     solid again by the hit), got {relocate:?}",
                    self.hit_seconds
                ));
            }
        }
        problems
    }
}

/// How a model's glowing materials follow its clips (game data, `None`: they keep their own
/// glow; 2026-12-06, the Crystal Crawler's crystals). Each clip may carry a glow curve, one value per
/// frame from -1 to 1: 0 is the material's own glow, 1 full, -1 dark. The curves of the clips the
/// whole body shows are mixed by their weights (pure [`glow_curve_value`]); `full_materials` follow
/// the whole curve and `dark_materials` only its dark half (eyes that go out on death but never
/// flare). `own_curves` gives a material its own curves instead (2026-12-07, the Crystal
/// Behemoth's crystals, gem and eyes each brighten their own way), following the whole curve.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct MonsterGlow {
    /// Frames per second of the curves (the clips' own frame rate).
    pub fps: f32,
    /// Clip name and its curve.
    pub curves: Vec<(String, Vec<f32>)>,
    /// glTF material names that follow the whole curve.
    pub full_materials: Vec<String>,
    /// glTF material names that follow only the dark half.
    pub dark_materials: Vec<String>,
    /// The emissive multiple a curve value of 1 means (the material's own glow is 1).
    pub full_factor: f32,
    /// Materials with curves of their own (whole curve, `full_factor`), each clip's curve by name.
    pub own_curves: Vec<MonsterMaterialCurves>,
}

/// One material's own glow curves (clip name and curve, -1 to 1 per frame at `MonsterGlow::fps`).
#[derive(Debug, Clone, PartialEq, Default)]
pub struct MonsterMaterialCurves {
    pub material: String,
    pub curves: Vec<(String, Vec<f32>)>,
}

/// The curve of `clip` in `curves` at `seconds` and `fps` (linear between frames, held after the
/// last), `None` when the clip has no curve. Pure.
fn sample_curves(curves: &[(String, Vec<f32>)], fps: f32, clip: &str, seconds: f32) -> Option<f32> {
    let (_, curve) = curves.iter().find(|(name, _)| name == clip)?;
    let last = curve.len().checked_sub(1)?;
    let frame = (seconds.max(0.0) * fps).min(last as f32);
    let below = frame.floor() as usize;
    let above = (below + 1).min(last);
    let blend = frame - below as f32;
    Some(curve[below] + (curve[above] - curve[below]) * blend)
}

/// The curves of `clips` (name, weight, time) in `curves` mixed by weight; clips without a curve
/// count as 0. Pure.
fn mixed_curves(curves: &[(String, Vec<f32>)], fps: f32, clips: &[(String, f32, f32)]) -> f32 {
    let total: f32 = clips.iter().map(|(_, weight, _)| weight.max(0.0)).sum();
    if total <= 0.0 {
        return 0.0;
    }
    clips
        .iter()
        .map(|(clip, weight, time)| {
            weight.max(0.0) * sample_curves(curves, fps, clip, *time).unwrap_or(0.0)
        })
        .sum::<f32>()
        / total
}

impl MonsterGlow {
    /// Every problem of the glow data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        if !(self.fps.is_finite() && self.fps > 0.0) {
            problems.push(format!(
                "{owner}: glow.fps must be more than 0, got {}",
                self.fps
            ));
        }
        if !(self.full_factor.is_finite() && self.full_factor >= 1.0) {
            problems.push(format!(
                "{owner}: glow.full_factor must be 1 or more, got {}",
                self.full_factor
            ));
        }
        if self.full_materials.is_empty()
            && self.dark_materials.is_empty()
            && self.own_curves.is_empty()
        {
            problems.push(format!("{owner}: glow names no material"));
        }
        let own = self.own_curves.iter().flat_map(|own| {
            own.curves
                .iter()
                .map(move |(clip, curve)| (format!("{clip}` of `{}", own.material), curve))
        });
        let shared = self
            .curves
            .iter()
            .map(|(clip, curve)| (clip.clone(), curve));
        for (clip, curve) in shared.chain(own) {
            if curve.is_empty() {
                problems.push(format!("{owner}: glow curve of `{clip}` is empty"));
            }
            if let Some(bad) = curve.iter().find(|value| !(-1.0..=1.0).contains(*value)) {
                problems.push(format!(
                    "{owner}: glow curve of `{clip}` has {bad}, outside -1 to 1"
                ));
            }
        }
        problems
    }

    /// The emissive multiple of each material with its own curves for the clips the whole body
    /// shows (name, weight, time). Pure.
    pub fn own_factors(&self, clips: &[(String, f32, f32)]) -> Vec<(String, f32)> {
        self.own_curves
            .iter()
            .map(|own| {
                let value = mixed_curves(&own.curves, self.fps, clips);
                (own.material.clone(), self.factors(value).0)
            })
            .collect()
    }

    /// The curve of `clip` at `seconds` (linear between frames, held after the last), `None` when
    /// the clip has no curve. Pure.
    pub fn sample(&self, clip: &str, seconds: f32) -> Option<f32> {
        sample_curves(&self.curves, self.fps, clip, seconds)
    }

    /// The emissive multiples of the full and the dark materials for a curve value. Pure.
    pub fn factors(&self, value: f32) -> (f32, f32) {
        let value = value.clamp(-1.0, 1.0);
        let full = if value >= 0.0 {
            1.0 + value * (self.full_factor - 1.0)
        } else {
            1.0 + value
        };
        (full, 1.0 + value.min(0.0))
    }
}

/// The glow curve value of what the whole body shows: the curves of `clips` (name, weight, time;
/// only whole-body clips) mixed by weight; clips without a curve count as 0. Pure.
pub fn glow_curve_value(glow: &MonsterGlow, clips: &[(String, f32, f32)]) -> f32 {
    mixed_curves(&glow.curves, glow.fps, clips)
}

/// A kind of monster (game data; the testbed's are placeholders).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterKind {
    /// Stable id, one word (the map's spots name it).
    pub id: String,
    pub name: String,
    pub health: u32,
    /// Metres per second (chasing).
    pub speed: f32,
    /// Metres per second walking home after a chase (`None`: [`MonsterKind::speed`]).
    pub return_speed: Option<f32>,
    /// It notices a player this near.
    pub notice_radius: f32,
    /// It gives up a chase this far from home.
    pub leash_radius: f32,
    pub attack: MonsterAttack,
    /// On first noticing a player (from `Idle`) it stands this long (its notice clip) before the
    /// chase; 0: it chases at once.
    pub notice_seconds: f32,
    /// After its death the body stays this long (its death clip plays), then goes; 0: at once.
    pub death_seconds: f32,
    pub respawn_seconds: f32,
    pub xp: u32,
    /// A table of the game's `LootTables` (`None`: drops nothing).
    pub loot_table: Option<String>,
    pub item_level: u32,
    /// Color (sRGB) of a tinted model ([`MonsterModel::tinted`]) and scale of its model (1: the
    /// model's own size).
    pub color: [f32; 3],
    pub scale: f32,
    /// Its body: capsule, hit shape and where its model stands (`None`: the contract's
    /// `CharacterSize`, a player's size). The one size source of the kind.
    pub size: Option<CharacterSize>,
    /// Its own model (`None`: [`MonstersConfig::model`]).
    pub model: Option<MonsterModel>,
    /// A ranged kind's rules (`None`: it closes in and swings, as the melee kinds do).
    pub ranged: Option<MonsterRanged>,
    /// A melee kind's committed strike on a spot (`None`: the arc swing; never with `ranged`).
    pub strike: Option<MonsterStrike>,
    /// A melee kind's committed sweep across the arc its weapon's tip sweeps (`None`: the arc
    /// swing; never with `ranged`, `strike` or `area`).
    pub sweep: Option<MonsterSweep>,
    /// An area attack around it (`None`: it swings, strikes or shoots; never with `ranged` or
    /// `strike`).
    pub area: Option<MonsterArea>,
    /// Its specials besides the basic attack (empty: one attack; mini-bosses have one, the Crystal
    /// Behemoth three). When its target is in a special's band and that special's cooldown is over
    /// it starts the first such in this order (`brain::pick_special`).
    pub specials: Vec<MonsterSpecial>,
    /// Seconds after any special's last hit before another special may start (0: only each
    /// special's own cooldown; the Behemoth's specials do not follow each other at once).
    pub special_gap_seconds: f32,
    /// A dungeon's boss (GDD section 3): its death clears the dungeon (the contract's
    /// `BossDefeated`) and it does not come back until the dungeon is reset (`DungeonReset`).
    pub boss: bool,
    /// Fighting it plays the boss music (the contract's `Fighting::boss_music`): the boss and
    /// the mini-bosses. Separate from `boss`, which also ends the dungeon.
    pub boss_music: bool,
    /// Its own sounds (`MonsterSounds::default()`: silent).
    pub sounds: MonsterSounds,
}

impl MonsterKind {
    /// Its body size (its own, or the players' `fallback`).
    pub fn body(&self, fallback: CharacterSize) -> CharacterSize {
        self.size.unwrap_or(fallback)
    }

    /// Metres per second while walking home.
    pub fn speed_home(&self) -> f32 {
        self.return_speed.unwrap_or(self.speed)
    }
}

/// One clip of a monster's model: its name in the file and its length.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterClip {
    pub name: String,
    pub seconds: f32,
}

/// A locomotion clip and the ground speed it was made for (`None`: it plays at rate 1 whatever
/// the speed).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterGait {
    pub clip: MonsterClip,
    pub speed: Option<f32>,
}

/// The attack clip and when in it the attack lands (its documented hit time).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterAttackClip {
    pub clip: MonsterClip,
    pub hit_seconds: f32,
}

/// One clip of a special's sequence and when it starts, seconds from the special's start.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSpecialPart {
    pub clip: MonsterClip,
    pub starts_at: f32,
}

/// The clips a special plays one after the other from its start (the mole: `burrow` at 0, its last
/// frame held while it is hidden, `emerge` at 1.6 s), each at rate 1, and the time in the sequence
/// its hit lands (equal to the kind's [`MonsterSpecial::hit_seconds`], checked).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterSpecialClips {
    pub parts: Vec<MonsterSpecialPart>,
    pub hit_seconds: f32,
}

impl MonsterSpecialClips {
    /// The clip showing `seconds` after the special's start and its time (a part holds its last
    /// frame until the next starts), or `None` once the last part has ended. Pure.
    pub fn at(&self, seconds: f32) -> Option<(&MonsterClip, f32)> {
        let part = self
            .parts
            .iter()
            .rev()
            .find(|part| part.starts_at <= seconds + 1e-4)?;
        let time = (seconds - part.starts_at).max(0.0);
        let last = self.parts.last().is_some_and(|last| last == part);
        if last && time >= part.clip.seconds {
            return None;
        }
        Some((&part.clip, time.min(part.clip.seconds)))
    }

    /// Seconds from the start to the end of the last part.
    pub fn seconds(&self) -> f32 {
        self.parts
            .last()
            .map_or(0.0, |part| part.starts_at + part.clip.seconds)
    }
}

/// The hit flinch and the bone mask it plays on over movement (`None`: only standing).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterHitClip {
    pub clip: MonsterClip,
    pub moving_mask: Option<String>,
}

/// Which clip of a model shows what (rules: `src/animate.rs`). Missing clips are simply not
/// played.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterClips {
    pub idle: MonsterClip,
    pub walk: MonsterGait,
    /// Faster than `run_from` it runs (`None`: it walks at every speed).
    pub run: Option<MonsterGait>,
    /// Backing away without turning (a ranged kind's `Mode::Back`; `None`: the walk is used).
    /// Its authored speed is how fast the clip was made for, a positive number.
    pub walk_back: Option<MonsterGait>,
    /// Ground speeds (m/s): below `walk_from` it stands, from `run_from` it runs.
    pub walk_from: f32,
    pub run_from: f32,
    /// Played from the start of the wind-up so its hit time lands at the wind-up's end.
    pub attack: Option<MonsterAttackClip>,
    /// Each special's sequence, in the order of [`MonsterKind::specials`] (empty: a kind without
    /// specials, or one drawn without clips).
    pub specials: Vec<MonsterSpecialClips>,
    pub hit: Option<MonsterHitClip>,
    /// Played while noticing ([`MonsterKind::notice_seconds`]).
    pub notice: Option<MonsterClip>,
    /// Played on death and held.
    pub death: Option<MonsterClip>,
    /// Crossfade time of every change (0.1 to 0.2 s look smooth).
    pub crossfade_seconds: f32,
}

/// A model monsters are drawn with (`None` in [`MonstersConfig::model`] and no
/// [`MonsterKind::model`]: a plain capsule).
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterModel {
    /// A glTF path in the app's assets, origin at the feet.
    pub path: String,
    pub scale: f32,
    /// Turn that points the model's front to -Z, radians.
    pub yaw: f32,
    /// A glTF file with the clips, bound by joint name (`None`: the model's own clips).
    pub clips_file: Option<String>,
    /// Bone masks the clips may play on (the engine's `AnimationSetup::masks`).
    pub masks: Vec<BoneMask>,
    pub clips: MonsterClips,
    /// Colored by its kind's [`MonsterKind::color`] (flat, replacing the texture) and red while
    /// winding up. Off keeps the model's own colors (a skinned monster: the tint colored its
    /// skin, and its attack clip is the telegraph).
    pub tinted: bool,
    /// Glowing materials that follow the clips (`None`: their own glow always).
    pub glow: Option<MonsterGlow>,
}

impl MonsterModel {
    /// Every problem of the model's data (empty when valid), naming `owner`.
    pub fn problems(&self, owner: &str) -> Vec<String> {
        let mut problems = Vec::new();
        let clips = &self.clips;
        let mut named: Vec<&MonsterClip> = vec![&clips.idle, &clips.walk.clip];
        named.extend(clips.run.as_ref().map(|gait| &gait.clip));
        named.extend(clips.walk_back.as_ref().map(|gait| &gait.clip));
        named.extend(clips.attack.as_ref().map(|attack| &attack.clip));
        named.extend(clips.hit.as_ref().map(|hit| &hit.clip));
        named.extend(clips.notice.as_ref());
        named.extend(clips.death.as_ref());
        for special in &clips.specials {
            named.extend(special.parts.iter().map(|part| &part.clip));
            let starts: Vec<f32> = special.parts.iter().map(|part| part.starts_at).collect();
            if starts.first() != Some(&0.0) || starts.windows(2).any(|pair| pair[1] <= pair[0]) {
                problems.push(format!(
                    "{owner}: the special's clips must start at 0 and then later and later, got \
                     {starts:?}"
                ));
            }
            if !(special.hit_seconds > 0.0 && special.hit_seconds <= special.seconds()) {
                problems.push(format!(
                    "{owner}: the special's hit time {} must be within its clips' {} s",
                    special.hit_seconds,
                    special.seconds()
                ));
            }
        }
        for clip in named {
            if !(clip.seconds.is_finite() && clip.seconds > 0.0) {
                problems.push(format!(
                    "{owner}: clip `{}` must last more than 0 s, got {}",
                    clip.name, clip.seconds
                ));
            }
        }
        for gait in std::iter::once(&clips.walk)
            .chain(clips.run.as_ref())
            .chain(clips.walk_back.as_ref())
        {
            if gait
                .speed
                .is_some_and(|speed| !(speed.is_finite() && speed > 0.0))
            {
                problems.push(format!(
                    "{owner}: gait `{}` speed must be more than 0",
                    gait.clip.name
                ));
            }
        }
        if let Some(attack) = &clips.attack
            && !(attack.hit_seconds > 0.0 && attack.hit_seconds <= attack.clip.seconds)
        {
            problems.push(format!(
                "{owner}: attack clip `{}` hit time {} must be within its {} s",
                attack.clip.name, attack.hit_seconds, attack.clip.seconds
            ));
        }
        if let Some(mask) = clips.hit.as_ref().and_then(|hit| hit.moving_mask.as_ref())
            && !self.masks.iter().any(|listed| &listed.name == mask)
        {
            problems.push(format!(
                "{owner}: hit mask `{mask}` is not in the model's masks"
            ));
        }
        if !(clips.walk_from > 0.0 && clips.walk_from < clips.run_from) {
            problems.push(format!(
                "{owner}: walk_from {} must be more than 0 and below run_from {}",
                clips.walk_from, clips.run_from
            ));
        }
        if !(clips.crossfade_seconds.is_finite() && clips.crossfade_seconds > 0.0) {
            problems.push(format!("{owner}: crossfade_seconds must be more than 0"));
        }
        if !(self.scale.is_finite() && self.scale > 0.0 && self.yaw.is_finite()) {
            problems.push(format!(
                "{owner}: model scale must be more than 0, yaw finite"
            ));
        }
        if let Some(glow) = &self.glow {
            problems.extend(glow.problems(owner));
        }
        problems
    }
}

/// Monster data and placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct MonstersConfig {
    pub kinds: Vec<MonsterKind>,
    /// How long a drop lies on the ground.
    pub drop_seconds: f32,
    /// How near a player must stand to open a drop.
    pub drop_reach: f32,
    /// Side of a navigation cell.
    pub nav_cell: f32,
    pub model: Option<MonsterModel>,
    /// How much stronger each tier above 1 makes a monster (its area's `AreaRules::tier`; a gate's
    /// rank E is tier 1): health, damage and experience are multiplied by this per tier above 1
    /// ([`tier_strength`]). 1: every tier alike (the default).
    pub strength_per_tier: f32,
}

impl MonstersConfig {
    pub fn kind(&self, id: &str) -> Option<&MonsterKind> {
        self.kinds.iter().find(|kind| kind.id == id)
    }

    /// The model a kind is drawn with: its own, else the shared one (`None`: a capsule).
    pub fn model_of<'a>(&'a self, kind: &'a MonsterKind) -> Option<&'a MonsterModel> {
        kind.model.as_ref().or(self.model.as_ref())
    }

    /// Every problem of the data (empty when valid).
    pub fn problems(&self) -> Vec<String> {
        let mut problems = Vec::new();
        for (index, kind) in self.kinds.iter().enumerate() {
            if self.kinds[..index].iter().any(|other| other.id == kind.id) {
                problems.push(format!("monster kind `{}` is listed twice", kind.id));
            }
            for (field, value) in [
                ("speed", kind.speed),
                ("notice_radius", kind.notice_radius),
                ("leash_radius", kind.leash_radius),
                ("respawn_seconds", kind.respawn_seconds),
                ("attack.reach", kind.attack.reach),
                ("scale", kind.scale),
                ("return_speed", kind.speed_home()),
            ] {
                if !(value.is_finite() && value > 0.0) {
                    problems.push(format!(
                        "monster kind `{}`: {field} must be more than 0, got {value}",
                        kind.id
                    ));
                }
            }
            if kind.health == 0 {
                problems.push(format!("monster kind `{}` has no health", kind.id));
            }
            for (field, value) in [
                ("notice_seconds", kind.notice_seconds),
                ("death_seconds", kind.death_seconds),
                ("attack.windup_seconds", kind.attack.windup_seconds),
                ("attack.recover_seconds", kind.attack.recover_seconds),
            ] {
                if !(value.is_finite() && value >= 0.0) {
                    problems.push(format!(
                        "monster kind `{}`: {field} must be 0 or more, got {value}",
                        kind.id
                    ));
                }
            }
            if let Some(size) = &kind.size
                && let Err(problem) = size.validate()
            {
                problems.push(format!("monster kind `{}`: size: {problem}", kind.id));
            }
            if let Some(model) = &kind.model {
                problems.extend(model.problems(&format!("monster kind `{}`", kind.id)));
            }
            if let Some(ranged) = &kind.ranged {
                problems.extend(
                    ranged.problems(&format!("monster kind `{}`", kind.id), kind.attack.reach),
                );
            }
            if let Some(strike) = &kind.strike {
                problems.extend(strike.problems(&format!("monster kind `{}`", kind.id)));
                if kind.ranged.is_some() {
                    problems.push(format!(
                        "monster kind `{}` has both `ranged` and `strike`: a kind attacks one way",
                        kind.id
                    ));
                }
            }
            if let Some(sweep) = &kind.sweep {
                let owner = format!("monster kind `{}`", kind.id);
                problems.extend(sweep.problems(&owner));
                if kind.ranged.is_some() || kind.strike.is_some() || kind.area.is_some() {
                    problems.push(format!(
                        "{owner} has `sweep` with `ranged`, `strike` or `area`: a kind attacks one way"
                    ));
                }
                if kind.attack.reach > sweep.reach {
                    problems.push(format!(
                        "{owner}: attack.reach {} is beyond sweep.reach {}: it would wind up at a \
                         player its sweep cannot reach",
                        kind.attack.reach, sweep.reach
                    ));
                }
            }
            if let Some(area) = &kind.area {
                problems.extend(
                    area.problems(&format!("monster kind `{}`", kind.id), kind.attack.reach),
                );
                if kind.ranged.is_some() || kind.strike.is_some() {
                    problems.push(format!(
                        "monster kind `{}` has `area` with `ranged` or `strike`: a kind attacks \
                         one way",
                        kind.id
                    ));
                }
            }
            let owner = format!("monster kind `{}`", kind.id);
            for (index, special) in kind.specials.iter().enumerate() {
                let owner = format!("{owner} special {index}");
                problems.extend(special.problems(&owner, kind.attack.reach));
                let clips = kind
                    .model
                    .as_ref()
                    .and_then(|model| model.clips.specials.get(index));
                if let Some(clips) = clips
                    && (clips.hit_seconds - special.hit_seconds).abs() > 1e-4
                {
                    problems.push(format!(
                        "{owner}: special.hit_seconds {} differs from its clips' hit time {}: the \
                         hit must land at the clips' hit time",
                        special.hit_seconds, clips.hit_seconds
                    ));
                }
            }
            if let Some(model) = &kind.model
                && !model.clips.specials.is_empty()
                && model.clips.specials.len() != kind.specials.len()
            {
                problems.push(format!(
                    "{owner}: its model has clips for {} specials but it has {}: give each special \
                     its clips, in the same order",
                    model.clips.specials.len(),
                    kind.specials.len()
                ));
            }
            if kind.sounds.specials.len() > kind.specials.len() {
                problems.push(format!(
                    "{owner}: sounds.specials lists {} specials but it has {}",
                    kind.sounds.specials.len(),
                    kind.specials.len()
                ));
            }
            if !(kind.special_gap_seconds.is_finite() && kind.special_gap_seconds >= 0.0) {
                problems.push(format!(
                    "{owner}: special_gap_seconds must be 0 or more, got {}",
                    kind.special_gap_seconds
                ));
            }
            problems.extend(kind.sounds.problems(&format!("monster kind `{}`", kind.id)));
        }
        if let Some(model) = &self.model {
            problems.extend(model.problems("the shared monster model"));
        }
        if !(self.strength_per_tier.is_finite() && self.strength_per_tier > 0.0) {
            problems.push(format!(
                "strength_per_tier must be more than 0, got {}",
                self.strength_per_tier
            ));
        }
        if !(self.nav_cell.is_finite() && self.nav_cell > 0.0) {
            problems.push(format!(
                "nav_cell must be more than 0, got {}",
                self.nav_cell
            ));
        }
        problems
    }
}

/// How much stronger than tier 1 a monster in an area of `tier` is: `per_tier` to the power of the
/// tiers above 1 (tier 0, the city, counts as 1). Pure.
pub fn tier_strength(per_tier: f32, tier: u32) -> f32 {
    per_tier.powi(tier.saturating_sub(1) as i32)
}

/// `amount` made `strength` times stronger, rounded, at least 1 when `amount` was. Pure.
pub fn scaled(amount: u32, strength: f32) -> u32 {
    if amount == 0 {
        return 0;
    }
    ((amount as f32 * strength).round() as u32).max(1)
}

/// The placeholder numbers with no kinds (a game adds its own).
impl Default for MonstersConfig {
    fn default() -> Self {
        Self {
            kinds: Vec::new(),
            drop_seconds: 120.0,
            drop_reach: 1.6,
            nav_cell: 0.5,
            model: None,
            strength_per_tier: 1.0,
        }
    }
}

/// On a monster (shared): what it is and what it is doing (its looks follow).
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Monster {
    pub kind: String,
    pub spot: String,
    pub mode: Mode,
    /// Swings so far: a rise shows a swing (and plays its bite).
    pub swings: u32,
    /// Hits that took points without killing: a rise plays its hurt cry.
    pub hurts: u32,
    /// Idle chitters so far: a rise plays one (`sounds.rs`).
    pub chitters: u32,
    /// Specials that landed so far: a rise plays the special's hit sound.
    pub specials: u32,
    /// Which of its kind's specials runs (or ran last): the index in [`MonsterKind::specials`], set
    /// in the tick one starts, so every machine draws, plays and hears that one.
    pub special: u32,
}

impl NetState for Monster {
    const ID: &'static str = "monsters.monster";
}

/// Adds monsters. Insert a [`MonstersConfig`] (with kinds) first.
pub struct MonstersModulePlugin;

impl Plugin for MonstersModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<MonstersConfig>();
        let problems = app.world().resource::<MonstersConfig>().problems();
        if !problems.is_empty() {
            panic!("invalid MonstersConfig:\n{}", problems.join("\n"));
        }
        app.init_resource::<VisualEffects>()
            .init_resource::<SoundEvents>()
            .init_resource::<life::SpotLives>()
            .init_resource::<brain::AreaGrids>()
            .register_net_state::<Monster>()
            .register_net_state::<special::MonsterMark>()
            .register_command(
                "monsters.kill_all",
                "monsters.kill_all",
                commands::kill_all_command,
            )
            .register_command(
                "monsters.respawn_now",
                "monsters.respawn_now",
                commands::respawn_now_command,
            )
            .register_command(
                "assert.monsters",
                "assert.monsters <alive>",
                commands::assert_count_command,
            )
            .register_command(
                "assert.monsters_seen",
                "assert.monsters_seen <count>",
                commands::assert_seen_command,
            )
            .register_command(
                "assert.monster_alive",
                "assert.monster_alive <spot>",
                commands::assert_alive_command,
            )
            .register_command(
                "assert.monster_dead",
                "assert.monster_dead <spot>",
                commands::assert_dead_command,
            )
            .register_command(
                "assert.monster_mode",
                "assert.monster_mode <spot> <idle|notice|chase|back|windup|recover|return|special|special_recover>",
                commands::assert_mode_command,
            )
            .register_command(
                "monsters.freeze",
                "monsters.freeze <spot|all> <on|off>",
                commands::freeze_command,
            )
            .register_command(
                "monsters.pose",
                "monsters.pose <spot|all> <clip|off> [seconds]",
                commands::pose_command,
            )
            .register_command(
                "assert.monster_clip",
                "assert.monster_clip <spot> <base|head> <clip|nothing>",
                commands::assert_clip_command,
            )
            .register_command(
                "assert.monster_body",
                "assert.monster_body <spot> <shown|gone>",
                commands::assert_body_command,
            )
            .register_command(
                "assert.monster_bite",
                "assert.monster_bite <spot> <ticks>",
                commands::assert_bite_command,
            )
            .register_command(
                "assert.monster_release",
                "assert.monster_release <spot> <ticks>",
                commands::assert_release_command,
            )
            .register_command(
                "assert.monster_telegraph",
                "assert.monster_telegraph <spot> <shown|gone>",
                commands::assert_telegraph_command,
            )
            .register_command(
                "assert.monster_fragments",
                "assert.monster_fragments <spot> <count>",
                commands::assert_fragments_command,
            )
            .register_command(
                "assert.monster_glow",
                "assert.monster_glow <spot> <material> <min> <max>",
                commands::assert_glow_command,
            )
            .register_command(
                "assert.monster_mark",
                "assert.monster_mark <spot> <shown|gone>",
                commands::assert_mark_command,
            )
            .register_command(
                "assert.monster_marks",
                "assert.monster_marks <spot> <count>",
                commands::assert_marks_command,
            )
            .register_command(
                "assert.monster_rocks",
                "assert.monster_rocks <spot> <count>",
                commands::assert_rocks_command,
            )
            .register_command(
                "assert.monster_dust",
                "assert.monster_dust <spot> <count>",
                commands::assert_dust_command,
            )
            .register_command(
                "assert.monster_intangible",
                "assert.monster_intangible <spot> <yes|no>",
                commands::assert_intangible_command,
            )
            .register_command(
                "assert.monster_relocated",
                "assert.monster_relocated <spot> <ticks>",
                commands::assert_relocated_command,
            )
            .register_command(
                "assert.monster_releases",
                "assert.monster_releases <spot> <ticks...>",
                commands::assert_releases_command,
            )
            .register_command(
                "assert.monster_crystals",
                "assert.monster_crystals <spot> <count>",
                commands::assert_crystals_command,
            )
            .register_command(
                "assert.monster_shockwave",
                "assert.monster_shockwave <spot> <shown|gone>",
                commands::assert_shockwave_command,
            )
            .register_command(
                "assert.monster_special",
                "assert.monster_special <spot> <index>",
                commands::assert_special_command,
            )
            .register_command(
                "monsters.special_cooldown",
                "monsters.special_cooldown <spot> <index> <seconds>",
                commands::special_cooldown_command,
            )
            .register_command(
                "assert.monster_projectiles",
                "assert.monster_projectiles <spot> <count>",
                commands::assert_projectiles_command,
            )
            .add_systems(
                FixedUpdate,
                (
                    (
                        life::spawn_due,
                        brain::think,
                        // After `think`, so a glob thrown this tick starts flying from where it
                        // left; its hits are written in `Act`, before health applies them.
                        shots::fly_monster_projectiles,
                        sounds::count_chitters,
                    )
                        .chain()
                        .in_set(GameplaySystems::Act),
                    (brain::log_bites, life::reward_deaths).in_set(GameplaySystems::Rewards),
                    (life::age_drops, life::remove_dead, life::reset_dungeons)
                        .chain()
                        .in_set(GameplaySystems::Drops),
                    looks::show_swings.after(GameplaySystems::Respawned),
                    sounds::play_monster_sounds.after(GameplaySystems::Respawned),
                    fighting::mark_fighting_monsters.after(GameplaySystems::Respawned),
                ),
            )
            .add_systems(
                Update,
                (
                    animate::animate_monsters,
                    looks::dress_monsters,
                    looks::flash_hit_monsters,
                    looks::glow_monsters,
                    shots::dress_monster_projectiles,
                    burst::show_telegraphs,
                    burst::throw_fragments,
                    special::show_marks,
                )
                    .chain(),
            );
    }
}
