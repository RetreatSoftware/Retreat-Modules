//! A skinned character with layered animations (crawler player character, 2026-12-01): which clips
//! play, on which layer, at which time and weight. Pure rules, no Bevy systems: [`Animator::step`]
//! takes what a machine knows about a character this frame and [`Animator::playback`] gives the
//! engine's clip list. `docs/modules/character_visuals.md` lists the rules in words.
//!
//! Layers (bone masks named in [`LayeredAnimations`]): the **base** (whole body: idle,
//! locomotion, jumps, dodges, death), **arms** (a weapon stance held over any base) and **upper**
//! (spine and above: attacks, block, cast, buff, hit flinch, over any base). Each layer crossfades
//! its clips over `crossfade_seconds`. Locomotion clips are in phase: one shared phase, so a walk
//! fading into a run keeps the feet in step.

use bevy::math::ops;
use bevy::prelude::*;
use retreat_engine_api::{BoneMask, ClipPlayback};
use retreat_gameplay_api::{AbilityLook, ShownActions, WeaponStyle};

/// One clip of the animation file and the numbers the rules need.
#[derive(Debug, Clone, PartialEq)]
pub struct ClipInfo {
    pub name: String,
    pub duration: f32,
    pub looping: bool,
    /// Locomotion: the ground speed (m/s) the clip was made for; 0 for others.
    pub speed: f32,
    /// Attacks: seconds into the clip where the hit lands; 0 for others.
    pub hit_time: f32,
}

/// A gait's four directions (clip names) and the speed they were made for.
#[derive(Debug, Clone, PartialEq)]
pub struct DirectionalGait {
    pub forward: String,
    pub back: String,
    pub left: String,
    pub right: String,
    pub speed: f32,
}

/// Four clips, one per direction relative to the facing.
#[derive(Debug, Clone, PartialEq)]
pub struct FourWays {
    pub forward: String,
    pub back: String,
    pub left: String,
    pub right: String,
}

/// What one way of fighting looks like: the stance held on the arms and the attack of each
/// combo step (the melee combo, 2026-12-08: the opening attack first; a ranged weapon has one).
#[derive(Debug, Clone, PartialEq)]
pub struct WeaponClips {
    pub stance: String,
    pub attacks: Vec<String>,
}

impl WeaponClips {
    /// The attack of combo step `step` (0 first); past the list, the steps wrap around.
    pub fn attack(&self, step: u32) -> &str {
        if self.attacks.is_empty() {
            return "";
        }
        &self.attacks[step as usize % self.attacks.len()]
    }
}

/// Every clip name and number of a layered character. A game builds it from its animation file's
/// description; [`LayeredAnimations::validate`] checks every named clip exists.
#[derive(Debug, Clone, PartialEq)]
pub struct LayeredAnimations {
    /// The glTF file with the clips (separate from the body).
    pub clips_file: String,
    pub clips: Vec<ClipInfo>,
    /// The bone masks, bottom layer first (the engine's layers).
    pub masks: Vec<BoneMask>,
    /// The mask of a weapon stance held while moving.
    pub arms_mask: String,
    /// The mask of attacks, block, cast, buff and hit over locomotion.
    pub upper_mask: String,
    pub idle: String,
    /// The slow walk (forward only) and its speed.
    pub walk: String,
    pub walk_speed: f32,
    pub jog: DirectionalGait,
    pub run: DirectionalGait,
    /// Forward only.
    pub sprint: String,
    pub sprint_speed: f32,
    /// Ground speeds where the gaits change (m/s): below `walk_from` the character stands.
    pub walk_from: f32,
    pub jog_from: f32,
    pub run_from: f32,
    pub sprint_from: f32,
    pub bare_hands: WeaponClips,
    pub one_handed: WeaponClips,
    pub two_handed: WeaponClips,
    pub bow: WeaponClips,
    pub staff: WeaponClips,
    pub block_raise: String,
    pub block_hold: String,
    pub jump_start: String,
    pub jump_air: String,
    pub jump_land: String,
    pub dodge: FourWays,
    pub hit: String,
    pub death: String,
    pub cast: String,
    pub buff: String,
    /// Crossfade time of every layer (0.1 to 0.2 s look smooth).
    pub crossfade_seconds: f32,
    /// How long bare hands keep their fists up after a punch or a hit.
    pub bare_hands_guard_seconds: f32,
}

impl LayeredAnimations {
    /// The clip named `name`.
    pub fn clip(&self, name: &str) -> Option<&ClipInfo> {
        self.clips.iter().find(|clip| clip.name == name)
    }

    fn duration(&self, name: &str) -> f32 {
        self.clip(name).map_or(1.0, |clip| clip.duration)
    }

    fn looping(&self, name: &str) -> bool {
        self.clip(name).is_some_and(|clip| clip.looping)
    }

    /// The stance and attack of a weapon style (`None`: bare hands).
    pub fn weapon(&self, style: Option<WeaponStyle>) -> &WeaponClips {
        match style {
            None => &self.bare_hands,
            Some(WeaponStyle::OneHanded) => &self.one_handed,
            Some(WeaponStyle::TwoHanded) => &self.two_handed,
            Some(WeaponStyle::Bow) => &self.bow,
            Some(WeaponStyle::Staff) => &self.staff,
        }
    }

    /// Every clip name the rules use, with the field it comes from.
    fn named_clips(&self) -> Vec<(&'static str, &str)> {
        let mut named = vec![
            ("idle", self.idle.as_str()),
            ("walk", self.walk.as_str()),
            ("sprint", self.sprint.as_str()),
            ("block_raise", self.block_raise.as_str()),
            ("block_hold", self.block_hold.as_str()),
            ("jump_start", self.jump_start.as_str()),
            ("jump_air", self.jump_air.as_str()),
            ("jump_land", self.jump_land.as_str()),
            ("hit", self.hit.as_str()),
            ("death", self.death.as_str()),
            ("cast", self.cast.as_str()),
            ("buff", self.buff.as_str()),
        ];
        for (field, gait) in [("jog", &self.jog), ("run", &self.run)] {
            for clip in [&gait.forward, &gait.back, &gait.left, &gait.right] {
                named.push((field, clip.as_str()));
            }
        }
        for clip in [
            &self.dodge.forward,
            &self.dodge.back,
            &self.dodge.left,
            &self.dodge.right,
        ] {
            named.push(("dodge", clip.as_str()));
        }
        for (field, weapon) in [
            ("bare_hands", &self.bare_hands),
            ("one_handed", &self.one_handed),
            ("two_handed", &self.two_handed),
            ("bow", &self.bow),
            ("staff", &self.staff),
        ] {
            named.push((field, weapon.stance.as_str()));
            for attack in &weapon.attacks {
                named.push((field, attack.as_str()));
            }
        }
        named
    }

    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, weapon) in [
            ("bare_hands", &self.bare_hands),
            ("one_handed", &self.one_handed),
            ("two_handed", &self.two_handed),
            ("bow", &self.bow),
            ("staff", &self.staff),
        ] {
            if weapon.attacks.is_empty() {
                return Err(format!("{field}: attacks must name at least one clip"));
            }
        }
        for (field, clip) in self.named_clips() {
            if self.clip(clip).is_none() {
                return Err(format!(
                    "{field}: clip `{clip}` is not in the clip list of `{}`",
                    self.clips_file
                ));
            }
        }
        for clip in &self.clips {
            if !(clip.duration.is_finite() && clip.duration > 0.0) {
                return Err(format!(
                    "clip `{}`: duration must be more than 0",
                    clip.name
                ));
            }
        }
        for mask in [&self.arms_mask, &self.upper_mask] {
            if !self.masks.iter().any(|listed| &listed.name == mask) {
                return Err(format!("mask `{mask}` is not in the masks list"));
            }
        }
        let speeds = [
            ("walk_from", self.walk_from),
            ("jog_from", self.jog_from),
            ("run_from", self.run_from),
            ("sprint_from", self.sprint_from),
        ];
        if speeds
            .iter()
            .any(|(_, speed)| !(speed.is_finite() && *speed > 0.0))
            || !(self.walk_from < self.jog_from
                && self.jog_from < self.run_from
                && self.run_from < self.sprint_from)
        {
            return Err(format!(
                "gait speeds must be more than 0 and rising: {speeds:?}"
            ));
        }
        for (field, speed) in [
            ("walk_speed", self.walk_speed),
            ("jog.speed", self.jog.speed),
            ("run.speed", self.run.speed),
            ("sprint_speed", self.sprint_speed),
            ("crossfade_seconds", self.crossfade_seconds),
        ] {
            if !(speed.is_finite() && speed > 0.0) {
                return Err(format!("{field} must be more than 0, got {speed}"));
            }
        }
        Ok(())
    }
}

/// The three layers, bottom first.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AnimationLayer {
    Base,
    Arms,
    Upper,
}

impl AnimationLayer {
    pub const ALL: [AnimationLayer; 3] = [
        AnimationLayer::Base,
        AnimationLayer::Arms,
        AnimationLayer::Upper,
    ];

    /// The word scripts use.
    pub fn name(self) -> &'static str {
        match self {
            AnimationLayer::Base => "base",
            AnimationLayer::Arms => "arms",
            AnimationLayer::Upper => "upper",
        }
    }
}

/// What a machine knows about a character this frame (all derived from shared state).
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct AnimatorInput {
    pub velocity: Vec3,
    /// Yaw the character faces (0 looks along -Z, positive turns left).
    pub facing: f32,
    pub grounded: bool,
    pub health: Option<u32>,
    pub shown: ShownActions,
    pub guard_raised: bool,
}

/// One clip of a layer with its weight and own time.
#[derive(Debug, Clone, PartialEq)]
pub struct LayerClip {
    pub clip: String,
    pub weight: f32,
    /// Seconds into the clip.
    pub time: f32,
    pub looping: bool,
    /// Playback rate this frame (time advances by `dt * rate`); gait clips take the shared
    /// phase instead.
    pub rate: f32,
    /// A gait clip: its time is the shared phase times its duration.
    pub in_phase: bool,
}

/// A one-shot started by an event, with its rate.
#[derive(Debug, Clone, PartialEq)]
pub struct Action {
    pub clip: String,
    /// Seconds since it started (in clip time: already scaled by `rate`).
    pub time: f32,
    pub rate: f32,
    /// Hold its last frame instead of ending (death).
    pub hold: bool,
    /// A combo step: at the hit the rate changes to the recovery's (`None`: one rate throughout).
    pub split: Option<ActionSplit>,
}

/// Where a combo step's clip changes rate: its part before the hit plays over the step's wind-up,
/// the rest over its longest recovery (a chained step cuts it by starting the next clip).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct ActionSplit {
    /// Seconds into the clip.
    pub hit_time: f32,
    /// The rate from the hit on.
    pub after_rate: f32,
}

impl Action {
    /// A one-shot of `clip` from its start at one `rate`.
    pub fn new(clip: impl Into<String>, rate: f32) -> Self {
        Self {
            clip: clip.into(),
            time: 0.0,
            rate,
            hold: false,
            split: None,
        }
    }

    /// Moves on by `dt` seconds, changing rate at the split when it is passed.
    pub fn advance(&mut self, dt: f32) {
        let mut left = dt;
        if let Some(split) = self.split
            && self.time < split.hit_time
        {
            let to_hit = (split.hit_time - self.time) / self.rate.max(1e-6);
            if left <= to_hit {
                self.time += left * self.rate;
                return;
            }
            self.time = split.hit_time;
            left -= to_hit;
            self.rate = split.after_rate;
            self.split = None;
        }
        self.time += left * self.rate;
    }
}

/// How a melee attack of the combo plays its clip (pure): the rate to the hit, so the clip's hit
/// lands at the end of the wind-up, and the rate after it, so the follow-through fills the
/// recovery. `None` when the clip has no hit time or the attack no wind-up (one rate then).
pub fn combo_attack_action(clip: &ClipInfo, windup: f32, recover: f32) -> Option<Action> {
    let hit = clip.hit_time;
    if !(hit > 0.0 && hit < clip.duration && windup > 0.0 && recover > 0.0) {
        return None;
    }
    Some(Action {
        split: Some(ActionSplit {
            hit_time: hit,
            after_rate: ((clip.duration - hit) / recover).clamp(0.1, 4.0),
        }),
        ..Action::new(clip.name.clone(), (hit / windup).clamp(0.25, 8.0))
    })
}

/// Every layered character's animation state on this machine (render only, not shared).
#[derive(Component, Debug, Clone, PartialEq, Default)]
pub struct Animator {
    /// Shared locomotion phase, 0 to 1 (0: the left foot touches down).
    pub phase: f32,
    pub layers: [Vec<LayerClip>; 3],
    /// A full-body one-shot (dodge, jump start, land, death).
    pub base_action: Option<Action>,
    /// An upper-body one-shot (attack, cast, buff, hit flinch).
    pub upper_action: Option<Action>,
    /// Block raise played, then the hold.
    pub guard_time: Option<f32>,
    /// Seconds left of bare hands' raised fists.
    pub fists_up: f32,
    /// What was seen last frame, to notice a rise.
    pub seen: Option<Seen>,
    /// The clock stopped (`visuals.freeze`): the pose holds.
    pub frozen: bool,
    /// A clip shown alone on the whole body at a fixed time (`visuals.pose`), for close-ups.
    pub posed: Option<(String, f32)>,
}

/// The counts and readings an [`Animator`] compares with the next frame.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Seen {
    pub attacks: u32,
    pub abilities: u32,
    pub dodges: u32,
    pub health: Option<u32>,
    pub grounded: bool,
    pub airborne_seconds: f32,
}

/// The ground velocity relative to the facing: x to the right, y forward.
pub fn relative_ground_velocity(velocity: Vec3, facing: f32) -> Vec2 {
    let (sin, cos) = ops::sin_cos(facing);
    let forward = Vec2::new(-sin, -cos);
    let right = Vec2::new(cos, -sin);
    let flat = velocity.xz();
    Vec2::new(flat.dot(right), flat.dot(forward))
}

/// Weights of the forward, right, back and left clips for a movement direction relative to the
/// facing (x right, y forward): the two neighbouring directions share by angle. Pure.
pub fn direction_weights(relative: Vec2) -> [f32; 4] {
    if relative.length_squared() < 1e-8 {
        return [1.0, 0.0, 0.0, 0.0];
    }
    // 0 forward, 90 right, 180 back, 270 left (degrees clockwise from forward).
    let degrees = ops::atan2(relative.x, relative.y)
        .to_degrees()
        .rem_euclid(360.0);
    // A tiny negative angle wraps to exactly 360: the share is taken within the sector, so it
    // stays in 0..1 (it was 4 there once, found by the game's backward walk test).
    let sector = degrees / 90.0;
    let share = sector - sector.floor();
    let lower = sector.floor() as usize % 4;
    let upper = (lower + 1) % 4;
    let mut weights = [0.0; 4];
    weights[lower] = 1.0 - share;
    weights[upper] += share;
    weights
}

impl Animator {
    /// Advances by `dt` seconds with what is known about the character now. Pure.
    pub fn step(&mut self, animations: &LayeredAnimations, input: &AnimatorInput, dt: f32) {
        let dt = if self.frozen { 0.0 } else { dt.max(0.0) };
        let alive = input.health.is_none_or(|health| health > 0);
        let seen = self.seen.unwrap_or(Seen {
            attacks: input.shown.attacks,
            abilities: input.shown.abilities,
            dodges: input.shown.dodges,
            health: input.health,
            grounded: input.grounded,
            airborne_seconds: 0.0,
        });
        let speed = input.velocity.xz().length();
        let relative = relative_ground_velocity(input.velocity, input.facing);

        // Actions already running move on; finished ones end.
        for action in [&mut self.base_action, &mut self.upper_action] {
            if let Some(running) = action {
                running.advance(dt);
                if !running.hold && running.time >= animations.duration(&running.clip) {
                    *action = None;
                }
            }
        }
        self.fists_up = (self.fists_up - dt).max(0.0);

        // Events: what rose since last frame.
        if !alive {
            if self
                .base_action
                .as_ref()
                .is_none_or(|a| a.clip != animations.death)
            {
                self.base_action = Some(Action {
                    clip: animations.death.clone(),
                    time: 0.0,
                    rate: 1.0,
                    hold: true,
                    split: None,
                });
            }
            self.upper_action = None;
        } else {
            if self.base_action.as_ref().is_some_and(|a| a.hold) {
                // Alive again (a respawn).
                self.base_action = None;
            }
            // Damage wins over everything seen in the same frame, and the hit reaction cancels
            // every other clip: a dodge, jump or landing on the base and an attack, cast or buff on
            // the upper body (the user's rule, 2026-12-09; the game holds the character still and
            // starts nothing meanwhile, contract `HitStun`).
            let hurt =
                matches!((seen.health, input.health), (Some(before), Some(now)) if now < before);
            let reacting = self
                .upper_action
                .as_ref()
                .is_some_and(|action| action.clip == animations.hit);
            if hurt {
                if input.shown.main_hand.is_none() {
                    self.fists_up = animations.bare_hands_guard_seconds;
                }
                self.base_action = None;
                self.upper_action = Some(Action {
                    clip: animations.hit.clone(),
                    time: 0.0,
                    rate: 1.0,
                    hold: false,
                    split: None,
                });
            } else if !reacting {
                // Nothing new starts over a running hit reaction.
                if input.shown.dodges != seen.dodges {
                    self.base_action = Some(Action {
                        clip: dodge_clip(animations, input.shown.dodge_direction).to_string(),
                        time: 0.0,
                        rate: 1.0,
                        hold: false,
                        split: None,
                    });
                } else if seen.grounded && !input.grounded && input.velocity.y > 1.0 {
                    self.base_action = Some(Action {
                        clip: animations.jump_start.clone(),
                        time: 0.0,
                        rate: 1.0,
                        hold: false,
                        split: None,
                    });
                } else if !seen.grounded
                    && input.grounded
                    && seen.airborne_seconds > 0.25
                    && speed < animations.jog_from
                    && self.base_action.is_none()
                {
                    self.base_action = Some(Action {
                        clip: animations.jump_land.clone(),
                        time: 0.0,
                        rate: 1.0,
                        hold: false,
                        split: None,
                    });
                }
                if input.shown.attacks != seen.attacks {
                    let weapon = animations.weapon(input.shown.attack_style);
                    let clip = weapon.attack(input.shown.attack_step);
                    let combo = animations.clip(clip).and_then(|info| {
                        combo_attack_action(
                            info,
                            input.shown.attack_windup_millis as f32 / 1000.0,
                            input.shown.attack_recover_millis as f32 / 1000.0,
                        )
                    });
                    self.upper_action = Some(combo.unwrap_or_else(|| {
                        let seconds = input.shown.attack_millis as f32 / 1000.0;
                        let duration = animations.duration(clip);
                        let rate = if seconds > 0.0 {
                            (duration / seconds).clamp(0.25, 4.0)
                        } else {
                            1.0
                        };
                        Action::new(clip, rate)
                    }));
                    if input.shown.attack_style.is_none() {
                        self.fists_up = animations.bare_hands_guard_seconds;
                    }
                } else if input.shown.abilities != seen.abilities {
                    let clip = match input.shown.ability {
                        AbilityLook::Cast => &animations.cast,
                        AbilityLook::Buff => &animations.buff,
                    };
                    self.upper_action = Some(Action {
                        clip: clip.clone(),
                        time: 0.0,
                        rate: 1.0,
                        hold: false,
                        split: None,
                    });
                }
            }
        }
        // Guard: raise, then hold.
        self.guard_time = if alive && input.guard_raised {
            Some(self.guard_time.map_or(0.0, |time| time + dt))
        } else {
            None
        };

        // The locomotion phase advances with the gait the character is in.
        let gait = gait_for(animations, speed, relative);
        let rate = gait.as_ref().map_or(1.0, |gait| gait.rate);
        let cycle = gait.as_ref().map_or(1.0, |gait| gait.cycle);
        if gait.is_some() {
            self.phase = (self.phase + dt * rate / cycle).rem_euclid(1.0);
        }

        // Targets per layer.
        let base_targets = self.base_targets(animations, input, gait.as_ref());
        let arms_targets = self.arms_targets(animations, input, alive, speed);
        let upper_targets = self.upper_targets(animations, alive);
        let fade = dt / animations.crossfade_seconds;
        let first_frame = self.seen.is_none();
        for (layer, targets) in [base_targets, arms_targets, upper_targets]
            .into_iter()
            .enumerate()
        {
            fade_layer(
                &mut self.layers[layer],
                &targets,
                if first_frame { 1.0 } else { fade },
                dt,
                self.phase,
                animations,
                // The base always shows something: a new clip with nothing else starts in full.
                layer == 0,
            );
        }

        let airborne_seconds = if input.grounded {
            0.0
        } else {
            seen.airborne_seconds + dt
        };
        self.seen = Some(Seen {
            attacks: input.shown.attacks,
            abilities: input.shown.abilities,
            dodges: input.shown.dodges,
            health: input.health,
            grounded: input.grounded,
            airborne_seconds,
        });
    }

    fn base_targets(
        &self,
        animations: &LayeredAnimations,
        input: &AnimatorInput,
        gait: Option<&GaitChoice>,
    ) -> Vec<Target> {
        if let Some(action) = &self.base_action {
            return vec![Target::action(action)];
        }
        if !input.grounded {
            return vec![Target::looped(&animations.jump_air, 1.0)];
        }
        match gait {
            None => vec![Target::looped(&animations.idle, 1.0)],
            Some(gait) => gait
                .clips
                .iter()
                .map(|(clip, weight)| Target {
                    clip: clip.clone(),
                    weight: *weight,
                    rate: gait.rate,
                    in_phase: true,
                    action_time: None,
                })
                .collect(),
        }
    }

    fn arms_targets(
        &self,
        animations: &LayeredAnimations,
        input: &AnimatorInput,
        alive: bool,
        _speed: f32,
    ) -> Vec<Target> {
        let dodging_or_dead = self.base_action.as_ref().is_some_and(|action| {
            action.hold || animations.dodge_clips().contains(&action.clip.as_str())
        });
        if !alive || dodging_or_dead {
            return Vec::new();
        }
        let style = input.shown.main_hand;
        if style.is_none() && self.fists_up <= 0.0 {
            return Vec::new();
        }
        vec![Target::looped(&animations.weapon(style).stance, 1.0)]
    }

    fn upper_targets(&self, animations: &LayeredAnimations, alive: bool) -> Vec<Target> {
        if !alive {
            return Vec::new();
        }
        if let Some(action) = &self.upper_action {
            return vec![Target::action(action)];
        }
        match self.guard_time {
            Some(time) if time < animations.duration(&animations.block_raise) => vec![Target {
                clip: animations.block_raise.clone(),
                weight: 1.0,
                rate: 1.0,
                in_phase: false,
                action_time: Some(time),
            }],
            Some(_) => vec![Target::looped(&animations.block_hold, 1.0)],
            None => Vec::new(),
        }
    }

    /// The engine's clip list: every clip with weight, in its mask, at its time. A clip wanted on
    /// two layers at once plays on the lower one only (the engine lists a clip once).
    pub fn playback(&self, animations: &LayeredAnimations) -> Vec<ClipPlayback> {
        if let Some((clip, time)) = &self.posed {
            return vec![ClipPlayback {
                time: Some(*time),
                ..ClipPlayback::once(clip.clone())
            }];
        }
        let mut clips: Vec<ClipPlayback> = Vec::new();
        for (layer, entries) in AnimationLayer::ALL.iter().zip(&self.layers) {
            let mask = match layer {
                AnimationLayer::Base => None,
                AnimationLayer::Arms => Some(animations.arms_mask.clone()),
                AnimationLayer::Upper => Some(animations.upper_mask.clone()),
            };
            for entry in entries {
                if entry.weight <= 0.0 || clips.iter().any(|listed| listed.clip == entry.clip) {
                    continue;
                }
                clips.push(ClipPlayback {
                    clip: entry.clip.clone(),
                    weight: entry.weight.clamp(0.0, 1.0),
                    speed: 1.0,
                    looping: entry.looping,
                    mask: mask.clone(),
                    time: Some(entry.time),
                });
            }
        }
        clips
    }

    /// The clips of a layer with weight above zero.
    pub fn playing(&self, layer: AnimationLayer) -> Vec<&LayerClip> {
        let index = AnimationLayer::ALL
            .iter()
            .position(|listed| *listed == layer)
            .unwrap_or(0);
        self.layers[index]
            .iter()
            .filter(|entry| entry.weight > 0.0)
            .collect()
    }
}

impl LayeredAnimations {
    fn dodge_clips(&self) -> [&str; 4] {
        [
            &self.dodge.forward,
            &self.dodge.back,
            &self.dodge.left,
            &self.dodge.right,
        ]
    }
}

/// The dodge clip for a direction relative to the look (x right, y forward): the nearest of the
/// four; no direction is forward.
pub fn dodge_clip(animations: &LayeredAnimations, direction: Vec2) -> &str {
    if direction.x.abs() > direction.y.abs() {
        if direction.x > 0.0 {
            &animations.dodge.right
        } else {
            &animations.dodge.left
        }
    } else if direction.y < 0.0 {
        &animations.dodge.back
    } else {
        &animations.dodge.forward
    }
}

/// A wanted clip of a layer.
#[derive(Debug, Clone, PartialEq)]
struct Target {
    clip: String,
    weight: f32,
    rate: f32,
    in_phase: bool,
    /// One-shots: the time to show (the action's own clock).
    action_time: Option<f32>,
}

impl Target {
    fn looped(clip: &str, weight: f32) -> Self {
        Self {
            clip: clip.to_string(),
            weight,
            rate: 1.0,
            in_phase: false,
            action_time: None,
        }
    }

    fn action(action: &Action) -> Self {
        Self {
            clip: action.clip.clone(),
            weight: 1.0,
            rate: action.rate,
            in_phase: false,
            action_time: Some(action.time),
        }
    }
}

/// The locomotion a ground speed and direction call for.
#[derive(Debug, Clone, PartialEq)]
pub struct GaitChoice {
    /// Clips and their weights (summing to 1).
    pub clips: Vec<(String, f32)>,
    /// Playback rate: ground speed / the gait's speed.
    pub rate: f32,
    /// Seconds of one cycle of the gait's main clip (the phase's length at rate 1).
    pub cycle: f32,
}

/// Which locomotion clips play at `speed` (m/s) moving `relative` to the facing (x right, y
/// forward), or `None` standing. Walk and sprint go forward only; moving another way at those
/// speeds uses the jog and run directions. Pure.
pub fn gait_for(animations: &LayeredAnimations, speed: f32, relative: Vec2) -> Option<GaitChoice> {
    if speed < animations.walk_from {
        return None;
    }
    let weights = direction_weights(relative);
    let mostly_forward = weights[0] >= 0.75;
    let single = |clip: &str, gait_speed: f32| GaitChoice {
        clips: vec![(clip.to_string(), 1.0)],
        rate: speed / gait_speed,
        cycle: animations.duration(clip),
    };
    let directional = |gait: &DirectionalGait| GaitChoice {
        clips: [&gait.forward, &gait.right, &gait.back, &gait.left]
            .into_iter()
            .zip(weights)
            .filter(|(_, weight)| *weight > 0.0)
            .map(|(clip, weight)| (clip.clone(), weight))
            .collect(),
        rate: speed / gait.speed,
        cycle: animations.duration(&gait.forward),
    };
    let choice = if speed < animations.jog_from {
        if mostly_forward {
            single(&animations.walk, animations.walk_speed)
        } else {
            directional(&animations.jog)
        }
    } else if speed < animations.run_from {
        directional(&animations.jog)
    } else if speed < animations.sprint_from || !mostly_forward {
        directional(&animations.run)
    } else {
        single(&animations.sprint, animations.sprint_speed)
    };
    Some(GaitChoice {
        rate: choice.rate.clamp(0.1, 4.0),
        ..choice
    })
}

/// Moves a layer's clips toward `targets`: weights by `fade` (of the whole way) per call, times by
/// their own rate (gait clips from the shared phase, actions from their clock). A clip that reached
/// weight 0 and is not wanted leaves. With `never_empty`, a target that would start alone (nothing
/// else showing) starts at full weight. Pure.
fn fade_layer(
    entries: &mut Vec<LayerClip>,
    targets: &[Target],
    fade: f32,
    dt: f32,
    phase: f32,
    animations: &LayeredAnimations,
    never_empty: bool,
) {
    let showing: f32 = entries.iter().map(|entry| entry.weight).sum();
    for target in targets {
        if !entries.iter().any(|entry| entry.clip == target.clip) {
            let start_full = never_empty && showing <= 0.0;
            entries.push(LayerClip {
                clip: target.clip.clone(),
                weight: if start_full { target.weight } else { 0.0 },
                time: 0.0,
                looping: animations.looping(&target.clip),
                rate: target.rate,
                in_phase: target.in_phase,
            });
        }
    }
    for entry in entries.iter_mut() {
        let wanted = targets.iter().find(|target| target.clip == entry.clip);
        let goal = wanted.map_or(0.0, |target| target.weight);
        if entry.weight < goal {
            entry.weight = (entry.weight + fade).min(goal);
        } else {
            entry.weight = (entry.weight - fade).max(goal);
        }
        if let Some(target) = wanted {
            entry.rate = target.rate;
            entry.in_phase = target.in_phase;
            if let Some(time) = target.action_time {
                entry.time = time;
                continue;
            }
        }
        let duration = animations.duration(&entry.clip);
        if entry.in_phase {
            entry.time = phase * duration;
        } else if entry.looping {
            entry.time = (entry.time + dt * entry.rate).rem_euclid(duration);
        } else {
            entry.time = (entry.time + dt * entry.rate).min(duration);
        }
    }
    entries.retain(|entry| {
        entry.weight > 0.0 || targets.iter().any(|target| target.clip == entry.clip)
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn directions_share_between_neighbours() {
        assert_eq!(direction_weights(Vec2::new(0.0, 1.0)), [1.0, 0.0, 0.0, 0.0]);
        let right = direction_weights(Vec2::new(1.0, 0.0));
        assert!((right[1] - 1.0).abs() < 1e-5, "{right:?}");
        let back = direction_weights(Vec2::new(0.0, -1.0));
        assert!((back[2] - 1.0).abs() < 1e-5, "{back:?}");
        let left = direction_weights(Vec2::new(-1.0, 0.0));
        assert!((left[3] - 1.0).abs() < 1e-5, "{left:?}");
        let diagonal = direction_weights(Vec2::new(1.0, 1.0));
        assert!((diagonal[0] - 0.5).abs() < 1e-5 && (diagonal[1] - 0.5).abs() < 1e-5);
        // Straight ahead with a rounding error to the left (atan2 of -0: 360 degrees).
        let ahead = direction_weights(Vec2::new(-6.6e-8, 1.5));
        assert!((ahead[0] - 1.0).abs() < 1e-5 && ahead.iter().all(|w| (0.0..=1.0).contains(w)));
        let back_left = direction_weights(Vec2::new(-1.0, -1.0));
        assert!((back_left[2] - 0.5).abs() < 1e-5 && (back_left[3] - 0.5).abs() < 1e-5);
    }

    #[test]
    fn velocity_is_measured_against_the_facing() {
        // Facing -Z (yaw 0): moving along -Z is forward, +X is right.
        let forward = relative_ground_velocity(Vec3::new(0.0, 0.0, -3.0), 0.0);
        assert!(forward.distance(Vec2::new(0.0, 3.0)) < 1e-5);
        let right = relative_ground_velocity(Vec3::new(2.0, 5.0, 0.0), 0.0);
        assert!(right.distance(Vec2::new(2.0, 0.0)) < 1e-5);
        // Facing -X (yaw +90 degrees): moving along +Z is to the left.
        let left = relative_ground_velocity(Vec3::new(0.0, 0.0, 1.0), std::f32::consts::FRAC_PI_2);
        assert!(left.distance(Vec2::new(-1.0, 0.0)) < 1e-5, "{left}");
    }
}
