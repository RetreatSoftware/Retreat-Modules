//! How a monster's model is animated (giant rat, 2026-12-03): which clips play, on which layer,
//! at which time, rate and weight. Pure rules ([`MonsterAnimator::step`], [`gait_for`]) and one
//! render-only system ([`animate_monsters`]) that feeds them each frame from shared state, so
//! every machine (server, the attacker's client, every other client) shows the same.
//!
//! Rules (`docs/modules/monsters.md` lists them in words):
//! - **Base layer (whole body):** idle standing; walk or run by ground speed (rate = ground speed
//!   / the clip's authored speed, the two gaits in one phase so a change keeps the feet in step);
//!   a one-shot action replaces them: the attack from the start of the wind-up (rate = the clip's
//!   hit time / the wind-up's seconds, so the hit lands exactly at the end of the wind-up, when
//!   the server applies the damage), notice while noticing, a hit flinch standing, death (held).
//! - **Head layer** (the hit clip's mask): the flinch over walk or run, and over the attack's
//!   recovery (after its hit time; the attack keeps playing underneath, never cut).
//! - A hit during the wind-up shows no flinch then (the telegraph stays clean): it waits and plays
//!   on the head the moment the attack passes its hit time ([`MonsterAnimator::flinch_waiting`]).
//! - Moving ends a whole-body notice or flinch (no sliding).
//! - Every change crossfades over the model's `crossfade_seconds`.

use bevy::prelude::*;
use retreat_engine_api::{ClipPlayback, PhysicsVelocity, RetiredEntity};
use retreat_gameplay_api::Health;

use crate::brain::Mode;
use crate::{Monster, MonsterClip, MonsterClips, MonstersConfig};

/// The two layers, bottom first.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MonsterLayer {
    /// The whole body.
    Base,
    /// The hit clip's mask (head and neck) over the base.
    Head,
}

impl MonsterLayer {
    /// The word scripts use.
    pub fn word(self) -> &'static str {
        match self {
            MonsterLayer::Base => "base",
            MonsterLayer::Head => "head",
        }
    }

    pub fn from_word(word: &str) -> Option<Self> {
        match word {
            "base" => Some(MonsterLayer::Base),
            "head" => Some(MonsterLayer::Head),
            _ => None,
        }
    }
}

/// What a machine knows about a monster this frame (all from shared state and its kind's data).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct MonsterAnimInput {
    /// Ground speed, m/s.
    pub speed: f32,
    pub mode: Mode,
    pub health: Option<u32>,
    /// Its kind's wind-up (the attack clip's hit time lands at its end).
    pub windup_seconds: f32,
    /// Its kind's notice time (the notice clip fills it).
    pub notice_seconds: f32,
    /// Which of its kind's specials runs or ran last (`Monster::special`).
    pub special: u32,
}

/// One clip of a layer with its weight and own time.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterLayerClip {
    pub clip: String,
    pub weight: f32,
    /// Seconds into the clip.
    pub time: f32,
    pub looping: bool,
    /// Playback rate this frame (time advances by `dt * rate`).
    pub rate: f32,
    /// A gait clip: its time is the shared phase times its length.
    pub in_phase: bool,
}

/// A one-shot started by an event.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterAction {
    pub clip: String,
    /// Seconds into the clip (already scaled by `rate`).
    pub time: f32,
    pub rate: f32,
    /// Hold the last frame instead of ending (death).
    pub hold: bool,
}

/// A wanted clip of a layer.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterTarget {
    pub clip: String,
    pub weight: f32,
    pub rate: f32,
    pub in_phase: bool,
    /// One-shots: the time to show (the action's own clock).
    pub action_time: Option<f32>,
}

/// The locomotion a ground speed calls for.
#[derive(Debug, Clone, PartialEq)]
pub struct MonsterGaitChoice {
    pub clip: String,
    /// Ground speed / the clip's authored speed (1 without one), within 0.25 to 4.
    pub rate: f32,
    /// Seconds of one cycle of the clip at rate 1.
    pub cycle: f32,
}

/// Which locomotion clip plays at `speed` (m/s) while the monster is in `mode`, or `None`
/// standing. Backing away (a ranged kind's `Mode::Back`) plays its own `walk_back` clip, whose
/// authored speed is a positive number like the others. Pure.
pub fn gait_for(clips: &MonsterClips, speed: f32, mode: Mode) -> Option<MonsterGaitChoice> {
    if speed < clips.walk_from {
        return None;
    }
    let backing = clips.walk_back.as_ref().filter(|_| mode == Mode::Back);
    let gait = match (backing, &clips.run) {
        (Some(back), _) => back,
        (None, Some(run)) if speed >= clips.run_from => run,
        _ => &clips.walk,
    };
    let rate = gait.speed.map_or(1.0, |authored| speed / authored);
    Some(MonsterGaitChoice {
        clip: gait.clip.name.clone(),
        rate: rate.clamp(0.25, 4.0),
        cycle: gait.clip.seconds,
    })
}

/// The attack clip's rate so its hit time lands at the end of a wind-up of `windup_seconds`. Pure.
pub fn attack_rate(hit_seconds: f32, windup_seconds: f32) -> f32 {
    if windup_seconds > 0.0 {
        (hit_seconds / windup_seconds).clamp(0.25, 4.0)
    } else {
        1.0
    }
}

/// Where a playing attack clip is: before its hit time (the wind-up) or after (the recovery).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AttackPhase {
    Windup,
    Recovery,
}

/// Which phase the attack in `action` is in, or `None` when the action is not the attack. The hit
/// tick itself counts as recovery (the damage lands then). Pure.
pub fn attack_phase(clips: &MonsterClips, action: Option<&MonsterAction>) -> Option<AttackPhase> {
    let attack = clips.attack.as_ref()?;
    let action = action.filter(|action| action.clip == attack.clip.name)?;
    // Times are summed tick by tick: allow float error at the hit tick.
    if action.time + 1e-4 < attack.hit_seconds {
        Some(AttackPhase::Windup)
    } else {
        Some(AttackPhase::Recovery)
    }
}

/// How far the playing attack clip is towards its hit time, 0 to 1 (`None`: the attack does not
/// play). The ground telegraph grows by it. Pure.
pub fn attack_phase_progress(clips: &MonsterClips, animator: &MonsterAnimator) -> Option<f32> {
    let attack = clips.attack.as_ref()?;
    let action = animator
        .action
        .as_ref()
        .filter(|action| action.clip == attack.clip.name)?;
    Some((action.time / attack.hit_seconds).clamp(0.0, 1.0))
}

/// Whether the sequence of special `index` at `seconds` is before its hit (`Windup`) or at and
/// after it (`Recovery`). Pure.
fn special_phase(clips: &MonsterClips, index: usize, seconds: f32) -> AttackPhase {
    let hit = clips
        .specials
        .get(index)
        .map_or(0.0, |special| special.hit_seconds);
    if seconds + 1e-4 < hit {
        AttackPhase::Windup
    } else {
        AttackPhase::Recovery
    }
}

/// A monster's animation state on this machine (render only, never shared).
#[derive(Component, Debug, Clone, PartialEq, Default)]
pub struct MonsterAnimator {
    /// Shared locomotion phase, 0 to 1.
    pub phase: f32,
    /// Base clips, then head clips.
    pub layers: [Vec<MonsterLayerClip>; 2],
    /// A whole-body one-shot (attack, notice, hit standing, death).
    pub action: Option<MonsterAction>,
    /// A head-masked one-shot (hit while moving, or during the attack's recovery).
    pub head_action: Option<MonsterAction>,
    /// Hit during the wind-up: the flinch plays on the head once the attack passes its hit time.
    pub flinch_waiting: bool,
    /// What was seen last frame, to notice a change.
    pub seen: Option<(Mode, Option<u32>)>,
    /// The clock stopped (`monsters.freeze`): the pose holds.
    pub frozen: bool,
    /// One clip alone on the whole body at a fixed time (`monsters.pose`), for close-ups.
    pub posed: Option<(String, f32)>,
    /// Seconds since the special began (its clips play one after the other on the whole body from
    /// it), `None` when no special plays.
    pub special_seconds: Option<f32>,
    /// Which special's sequence `special_seconds` counts (an index into `MonsterClips::specials`).
    pub special_index: usize,
}

fn clip_seconds(clips: &MonsterClips, name: &str) -> f32 {
    let mut all: Vec<&MonsterClip> = vec![&clips.idle, &clips.walk.clip];
    all.extend(clips.run.as_ref().map(|gait| &gait.clip));
    all.extend(clips.walk_back.as_ref().map(|gait| &gait.clip));
    all.extend(clips.attack.as_ref().map(|attack| &attack.clip));
    all.extend(clips.hit.as_ref().map(|hit| &hit.clip));
    all.extend(clips.notice.as_ref());
    all.extend(clips.death.as_ref());
    for special in &clips.specials {
        all.extend(special.parts.iter().map(|part| &part.clip));
    }
    all.into_iter()
        .find(|clip| clip.name == name)
        .map_or(1.0, |clip| clip.seconds)
}

fn is_looping(clips: &MonsterClips, name: &str) -> bool {
    name == clips.idle.name
        || name == clips.walk.clip.name
        || clips.run.as_ref().is_some_and(|run| run.clip.name == name)
        || clips
            .walk_back
            .as_ref()
            .is_some_and(|back| back.clip.name == name)
}

fn one_shot(clip: &MonsterClip, rate: f32, hold: bool) -> MonsterAction {
    MonsterAction {
        clip: clip.name.clone(),
        time: 0.0,
        rate,
        hold,
    }
}

impl MonsterAnimator {
    /// Advances by `dt` seconds with what is known about the monster now. Pure.
    pub fn step(&mut self, clips: &MonsterClips, input: &MonsterAnimInput, dt: f32) {
        let dt = if self.frozen { 0.0 } else { dt.max(0.0) };
        let alive = input.health.is_none_or(|health| health > 0);
        let (seen_mode, seen_health) = self.seen.unwrap_or((input.mode, input.health));
        let moving = input.speed >= clips.walk_from;
        let attack_clip = clips
            .attack
            .as_ref()
            .map(|attack| attack.clip.name.as_str());
        let head_flinch = clips
            .hit
            .as_ref()
            .filter(|hit| hit.moving_mask.is_some())
            .map(|hit| &hit.clip);

        // Running actions move on; finished ones end.
        for action in [&mut self.action, &mut self.head_action] {
            if let Some(running) = action {
                let seconds = clip_seconds(clips, &running.clip);
                running.time += dt * running.rate;
                if running.hold {
                    running.time = running.time.min(seconds);
                } else if running.time >= seconds {
                    *action = None;
                }
            }
        }

        // A special's sequence moves on and picks the clip it shows; it ends with its last clip.
        if let Some(seconds) = self.special_seconds.as_mut() {
            *seconds += dt;
            let showing = clips
                .specials
                .get(self.special_index)
                .and_then(|special| special.at(*seconds))
                .map(|(clip, time)| MonsterAction {
                    clip: clip.name.clone(),
                    time,
                    rate: 1.0,
                    hold: false,
                });
            if showing.is_none() {
                self.special_seconds = None;
            }
            self.action = showing;
        }

        if !alive {
            self.special_seconds = None;
            if let Some(death) = &clips.death
                && self.action.as_ref().is_none_or(|a| a.clip != death.name)
            {
                self.action = Some(one_shot(death, 1.0, true));
            }
            self.head_action = None;
            self.flinch_waiting = false;
        } else {
            if self.action.as_ref().is_some_and(|action| action.hold) {
                self.action = None;
            }
            let mode_changed = self.seen.is_some() && seen_mode != input.mode;
            let hurt =
                matches!((seen_health, input.health), (Some(before), Some(now)) if now < before);
            let index = self.special_index;
            let special_phase_now = self
                .special_seconds
                .map(|seconds| special_phase(clips, index, seconds));
            if mode_changed
                && input.mode == Mode::Special
                && let Some(special) = clips.specials.get(input.special as usize)
            {
                self.special_index = input.special as usize;
                self.special_seconds = Some(0.0);
                self.action = special.at(0.0).map(|(clip, time)| MonsterAction {
                    clip: clip.name.clone(),
                    time,
                    rate: 1.0,
                    hold: false,
                });
                self.head_action = None;
                self.flinch_waiting = hurt && head_flinch.is_some();
            } else if mode_changed
                && input.mode == Mode::Windup
                && let Some(attack) = &clips.attack
            {
                self.special_seconds = None;
                let rate = attack_rate(attack.hit_seconds, input.windup_seconds);
                self.action = Some(one_shot(&attack.clip, rate, false));
                self.head_action = None;
                // Hit in the very tick the wind-up starts: the flinch waits like any other.
                self.flinch_waiting = hurt && head_flinch.is_some();
            } else if mode_changed
                && input.mode == Mode::Notice
                && let Some(notice) = &clips.notice
            {
                let rate = if input.notice_seconds > 0.0 {
                    (notice.seconds / input.notice_seconds).clamp(0.25, 4.0)
                } else {
                    1.0
                };
                self.action = Some(one_shot(notice, rate, false));
            } else if hurt && let Some(hit) = &clips.hit {
                match special_phase_now.or(attack_phase(clips, self.action.as_ref())) {
                    // The attack is never cut: during the wind-up the flinch waits for the hit
                    // time; during the recovery it plays on the head over the attack.
                    Some(AttackPhase::Windup) => self.flinch_waiting = head_flinch.is_some(),
                    Some(AttackPhase::Recovery) => {
                        if let Some(flinch) = head_flinch {
                            self.head_action = Some(one_shot(flinch, 1.0, false));
                        }
                    }
                    None => match (&hit.moving_mask, moving) {
                        (_, false) => self.action = Some(one_shot(&hit.clip, 1.0, false)),
                        (Some(_), true) => {
                            self.head_action = Some(one_shot(&hit.clip, 1.0, false));
                        }
                        (None, true) => {}
                    },
                }
            }
            // A flinch that waited through the wind-up plays once the attack passes its hit time
            // (or at once if the attack ended some other way).
            let index = self.special_index;
            let phase_now = self
                .special_seconds
                .map(|seconds| special_phase(clips, index, seconds))
                .or(attack_phase(clips, self.action.as_ref()));
            if self.flinch_waiting && phase_now != Some(AttackPhase::Windup) {
                self.flinch_waiting = false;
                if let Some(flinch) = head_flinch {
                    self.head_action = Some(one_shot(flinch, 1.0, false));
                }
            }
            // Moving ends a whole-body notice or flinch: the gait takes over, no sliding.
            // Moving after the special's recovery ends its sequence (no sliding).
            if moving && !matches!(input.mode, Mode::Special | Mode::SpecialRecover) {
                self.special_seconds = None;
            }
            if moving
                && self.special_seconds.is_none()
                && self
                    .action
                    .as_ref()
                    .is_some_and(|action| Some(action.clip.as_str()) != attack_clip)
            {
                self.action = None;
            }
        }

        let gait = gait_for(clips, input.speed, input.mode);
        if let Some(gait) = &gait {
            self.phase = (self.phase + dt * gait.rate / gait.cycle).rem_euclid(1.0);
        }
        let targets = self.targets(clips, gait.as_ref());
        let fade = if self.seen.is_none() {
            1.0
        } else {
            dt / clips.crossfade_seconds
        };
        for (layer, wanted) in targets.iter().enumerate() {
            fade_layer(
                &mut self.layers[layer],
                wanted,
                fade,
                dt,
                self.phase,
                clips,
                layer == 0,
            );
        }
        self.seen = Some((input.mode, input.health));
    }

    /// The clips each layer wants now (base, head). Pure.
    pub fn targets(
        &self,
        clips: &MonsterClips,
        gait: Option<&MonsterGaitChoice>,
    ) -> [Vec<MonsterTarget>; 2] {
        let action_target = |action: &MonsterAction| MonsterTarget {
            clip: action.clip.clone(),
            weight: 1.0,
            rate: action.rate,
            in_phase: false,
            action_time: Some(action.time),
        };
        let base = match (&self.action, gait) {
            (Some(action), _) => vec![action_target(action)],
            (None, Some(gait)) => vec![MonsterTarget {
                clip: gait.clip.clone(),
                weight: 1.0,
                rate: gait.rate,
                in_phase: true,
                action_time: None,
            }],
            (None, None) => vec![MonsterTarget {
                clip: clips.idle.name.clone(),
                weight: 1.0,
                rate: 1.0,
                in_phase: false,
                action_time: None,
            }],
        };
        let head = self.head_action.iter().map(action_target).collect();
        [base, head]
    }

    /// The engine's clip list: base clips on the whole body, head clips on the hit's mask. A clip
    /// wanted on both plays on the base only (the engine lists a clip once).
    pub fn playback(&self, clips: &MonsterClips) -> Vec<ClipPlayback> {
        if let Some((clip, time)) = &self.posed {
            return vec![ClipPlayback {
                time: Some(*time),
                ..ClipPlayback::once(clip.clone())
            }];
        }
        let head_mask = clips.hit.as_ref().and_then(|hit| hit.moving_mask.clone());
        let mut list: Vec<ClipPlayback> = Vec::new();
        for (layer, entries) in self.layers.iter().enumerate() {
            let mask = if layer == 0 { None } else { head_mask.clone() };
            if layer == 1 && mask.is_none() {
                continue;
            }
            for entry in entries {
                if entry.weight <= 0.0 || list.iter().any(|listed| listed.clip == entry.clip) {
                    continue;
                }
                list.push(ClipPlayback {
                    clip: entry.clip.clone(),
                    weight: entry.weight.clamp(0.0, 1.0),
                    speed: 1.0,
                    looping: entry.looping,
                    mask: mask.clone(),
                    time: Some(entry.time),
                });
            }
        }
        list
    }

    /// The clips of a layer with weight above zero.
    pub fn playing(&self, layer: MonsterLayer) -> Vec<&MonsterLayerClip> {
        let index = match layer {
            MonsterLayer::Base => 0,
            MonsterLayer::Head => 1,
        };
        self.layers[index]
            .iter()
            .filter(|entry| entry.weight > 0.0)
            .collect()
    }
}

/// Moves a layer's clips toward `targets` by `fade` of the whole way, times by their own rate
/// (gait clips from the shared phase, actions from their clock). With `never_empty`, a target that
/// would start alone starts at full weight. Pure.
fn fade_layer(
    entries: &mut Vec<MonsterLayerClip>,
    targets: &[MonsterTarget],
    fade: f32,
    dt: f32,
    phase: f32,
    clips: &MonsterClips,
    never_empty: bool,
) {
    let showing: f32 = entries.iter().map(|entry| entry.weight).sum();
    for target in targets {
        if !entries.iter().any(|entry| entry.clip == target.clip) {
            let start_full = never_empty && showing <= 0.0;
            entries.push(MonsterLayerClip {
                clip: target.clip.clone(),
                weight: if start_full { target.weight } else { 0.0 },
                time: 0.0,
                looping: is_looping(clips, &target.clip),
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
        let seconds = clip_seconds(clips, &entry.clip);
        if entry.in_phase {
            entry.time = phase * seconds;
        } else if entry.looping {
            entry.time = (entry.time + dt * entry.rate).rem_euclid(seconds);
        } else {
            entry.time = (entry.time + dt * entry.rate).min(seconds);
        }
    }
    entries.retain(|entry| {
        entry.weight > 0.0 || targets.iter().any(|target| target.clip == entry.clip)
    });
}

type Animated<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        &'static Monster,
        Option<&'static PhysicsVelocity>,
        Option<&'static Health>,
        Option<&'static mut MonsterAnimator>,
    ),
    Without<RetiredEntity>,
>;

/// Steps every modelled monster's [`MonsterAnimator`] once a frame (render only, every machine).
/// Frame time is the virtual clock, so under a command script every frame is one fixed tick and
/// the pictures are the same on every run.
pub(crate) fn animate_monsters(
    mut monsters: Animated,
    config: Res<MonstersConfig>,
    time: Res<Time>,
    mut commands: Commands,
) {
    let dt = time.delta_secs();
    for (entity, monster, velocity, health, animator) in &mut monsters {
        let Some(kind) = config.kind(&monster.kind) else {
            continue;
        };
        let Some(model) = config.model_of(kind) else {
            continue;
        };
        let input = MonsterAnimInput {
            speed: velocity.map_or(0.0, |velocity| velocity.linear.xz().length()),
            mode: monster.mode,
            health: health.map(Health::current),
            windup_seconds: kind.attack.windup_seconds,
            notice_seconds: kind.notice_seconds,
            special: monster.special,
        };
        match animator {
            Some(mut animator) => animator.step(&model.clips, &input, dt),
            None => {
                let mut animator = MonsterAnimator::default();
                animator.step(&model.clips, &input, 0.0);
                commands.entity(entity).insert(animator);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{MonsterAttackClip, MonsterGait, MonsterHitClip};

    fn clip(name: &str, seconds: f32) -> MonsterClip {
        MonsterClip {
            name: name.to_string(),
            seconds,
        }
    }

    /// The giant rat's numbers (`giant_rat_animations.json`).
    fn rat() -> MonsterClips {
        MonsterClips {
            idle: clip("idle", 3.0),
            walk: MonsterGait {
                clip: clip("walk", 0.3667),
                speed: Some(1.5),
            },
            run: Some(MonsterGait {
                clip: clip("run", 0.3333),
                speed: Some(4.5),
            }),
            walk_back: None,
            walk_from: 0.3,
            run_from: 3.0,
            specials: Vec::new(),
            attack: Some(MonsterAttackClip {
                clip: clip("bite", 1.1),
                hit_seconds: 0.5,
            }),
            hit: Some(MonsterHitClip {
                clip: clip("hit", 0.4667),
                moving_mask: Some("head".to_string()),
            }),
            notice: Some(clip("notice", 0.6)),
            death: Some(clip("death", 1.2)),
            crossfade_seconds: 0.15,
        }
    }

    fn input(speed: f32, mode: Mode, health: u32) -> MonsterAnimInput {
        MonsterAnimInput {
            speed,
            mode,
            health: Some(health),
            windup_seconds: 0.5,
            notice_seconds: 0.6,
            special: 0,
        }
    }

    const TICK: f32 = 1.0 / 64.0;

    fn run(animator: &mut MonsterAnimator, clips: &MonsterClips, at: MonsterAnimInput, ticks: u32) {
        for _ in 0..ticks {
            animator.step(clips, &at, TICK);
        }
    }

    fn top(animator: &MonsterAnimator, layer: MonsterLayer) -> Option<(String, f32)> {
        animator
            .playing(layer)
            .into_iter()
            .max_by(|a, b| a.weight.total_cmp(&b.weight))
            .map(|entry| (entry.clip.clone(), entry.time))
    }

    #[test]
    fn gaits_follow_ground_speed_at_rate_speed_over_authored_speed() {
        let clips = rat();
        assert_eq!(gait_for(&clips, 0.1, Mode::Idle), None);
        let walk = gait_for(&clips, 1.5, Mode::Return).expect("walks");
        assert_eq!((walk.clip.as_str(), walk.rate), ("walk", 1.0));
        let slow = gait_for(&clips, 0.75, Mode::Return).expect("walks");
        assert!((slow.rate - 0.5).abs() < 1e-6);
        let run = gait_for(&clips, 4.5, Mode::Chase).expect("runs");
        assert_eq!((run.clip.as_str(), run.rate), ("run", 1.0));
        assert!((gait_for(&clips, 3.6, Mode::Chase).expect("runs").rate - 0.8).abs() < 1e-6);
    }

    #[test]
    fn standing_it_idles_and_moving_it_crossfades_into_the_gait() {
        let clips = rat();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(0.0, Mode::Idle, 25), 4);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "idle");
        run(&mut animator, &clips, input(4.5, Mode::Chase, 25), 4);
        // Mid crossfade: both show.
        assert_eq!(animator.playing(MonsterLayer::Base).len(), 2);
        run(&mut animator, &clips, input(4.5, Mode::Chase, 25), 10);
        assert_eq!(animator.playing(MonsterLayer::Base).len(), 1);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "run");
    }

    #[test]
    fn the_bite_starts_with_the_windup_and_its_hit_time_lands_at_the_windup_end() {
        let clips = rat();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(4.5, Mode::Chase, 25), 20);
        // The server applies the bite 32 ticks (0.5 s) after the tick its wind-up began: the
        // frame of that tick shows the clip's start, 32 frames later its hit time.
        run(&mut animator, &clips, input(0.0, Mode::Windup, 25), 1 + 32);
        let (clip, time) = top(&animator, MonsterLayer::Base).unwrap();
        assert_eq!(clip, "bite");
        assert!((time - 0.5).abs() < 1e-4, "bite at {time} s at the hit");
        // A faster wind-up plays the clip faster so the hit still lands at its end.
        let mut quick = MonsterAnimator::default();
        let mut fast = input(0.0, Mode::Chase, 25);
        quick.step(&clips, &fast, TICK);
        fast.mode = Mode::Windup;
        fast.windup_seconds = 0.25;
        run(&mut quick, &clips, fast, 1 + 16);
        let (_, time) = top(&quick, MonsterLayer::Base).unwrap();
        assert!((time - 0.5).abs() < 1e-4, "{time}");
        // Recovery plays the rest; a hit meanwhile does not cut it.
        run(&mut animator, &clips, input(0.0, Mode::Recover, 20), 10);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "bite");
        run(&mut animator, &clips, input(0.0, Mode::Recover, 20), 28);
        run(&mut animator, &clips, input(0.0, Mode::Chase, 20), 20);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "idle");
    }

    #[test]
    fn a_hit_flinches_the_whole_body_standing_and_the_head_over_a_run() {
        let clips = rat();
        let mut standing = MonsterAnimator::default();
        run(&mut standing, &clips, input(0.0, Mode::Idle, 25), 3);
        run(&mut standing, &clips, input(0.0, Mode::Idle, 20), 12);
        assert_eq!(top(&standing, MonsterLayer::Base).unwrap().0, "hit");
        let mut running = MonsterAnimator::default();
        run(&mut running, &clips, input(4.5, Mode::Chase, 25), 3);
        run(&mut running, &clips, input(4.5, Mode::Chase, 20), 12);
        assert_eq!(top(&running, MonsterLayer::Base).unwrap().0, "run");
        assert_eq!(top(&running, MonsterLayer::Head).unwrap().0, "hit");
        let list = running.playback(&clips);
        assert!(
            list.iter()
                .any(|clip| clip.clip == "hit" && clip.mask.as_deref() == Some("head"))
        );
        // The flinch ends with its clip.
        run(&mut running, &clips, input(4.5, Mode::Chase, 20), 40);
        assert!(running.playing(MonsterLayer::Head).is_empty());
    }

    /// A rat that has bitten once (base: the bite, `ticks` after its wind-up began, health 25).
    fn biting(ticks: u32) -> MonsterAnimator {
        let clips = rat();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(0.0, Mode::Chase, 25), 20);
        run(
            &mut animator,
            &clips,
            input(0.0, Mode::Windup, 25),
            1 + ticks,
        );
        animator
    }

    #[test]
    fn a_hit_in_the_bites_recovery_flinches_the_head_over_the_bite_without_cutting_it() {
        let clips = rat();
        let mut animator = biting(32);
        assert_eq!(
            attack_phase(&clips, animator.action.as_ref()),
            Some(AttackPhase::Recovery)
        );
        let bite_before = top(&animator, MonsterLayer::Base).unwrap().1;
        run(&mut animator, &clips, input(0.0, Mode::Recover, 20), 6);
        let (base, time) = top(&animator, MonsterLayer::Base).unwrap();
        assert_eq!(base, "bite", "the bite keeps playing");
        assert!(
            time > bite_before,
            "the bite moves on: {bite_before} -> {time}"
        );
        assert_eq!(top(&animator, MonsterLayer::Head).unwrap().0, "hit");
        assert!(
            animator
                .playback(&clips)
                .iter()
                .any(|clip| clip.clip == "hit" && clip.mask.as_deref() == Some("head"))
        );
    }

    #[test]
    fn a_hit_in_the_windup_waits_and_flinches_the_head_at_the_bites_hit_time() {
        let clips = rat();
        let mut animator = biting(10);
        assert_eq!(
            attack_phase(&clips, animator.action.as_ref()),
            Some(AttackPhase::Windup)
        );
        // Hit 11 ticks into the wind-up: nothing shows until the hit time (tick 32).
        run(&mut animator, &clips, input(0.0, Mode::Windup, 20), 21);
        assert!(animator.flinch_waiting);
        assert!(
            animator.playing(MonsterLayer::Head).is_empty(),
            "the telegraph stays clean"
        );
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "bite");
        // The hit tick: the flinch starts on the head, the bite plays on underneath.
        run(&mut animator, &clips, input(0.0, Mode::Recover, 20), 1);
        assert!(!animator.flinch_waiting);
        assert_eq!(
            animator.head_action.as_ref().map(|a| a.clip.as_str()),
            Some("hit")
        );
        run(&mut animator, &clips, input(0.0, Mode::Recover, 20), 6);
        assert_eq!(top(&animator, MonsterLayer::Head).unwrap().0, "hit");
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "bite");
        // A new wind-up ends a flinch still playing (its telegraph stays clean too).
        run(&mut animator, &clips, input(0.0, Mode::Chase, 20), 1);
        run(&mut animator, &clips, input(0.0, Mode::Windup, 20), 12);
        assert!(animator.playing(MonsterLayer::Head).is_empty());
    }

    /// The ironclaw mole's ambush: burrow (1.3 s) from the start, emerge (1.6 s) from 1.6 s, hit 2.0 s.
    fn burrower() -> MonsterClips {
        let mut clips = rat();
        clips.specials = vec![crate::MonsterSpecialClips {
            parts: vec![
                crate::MonsterSpecialPart {
                    clip: clip("burrow", 1.3),
                    starts_at: 0.0,
                },
                crate::MonsterSpecialPart {
                    clip: clip("emerge", 1.6),
                    starts_at: 1.6,
                },
            ],
            hit_seconds: 2.0,
        }];
        clips
    }

    #[test]
    fn a_special_plays_its_parts_on_the_servers_clock_and_holds_hidden_between_them() {
        let clips = burrower();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(0.0, Mode::Chase, 300), 4);
        // The start tick starts the first part at its first frame (it then fades in).
        run(&mut animator, &clips, input(0.0, Mode::Special, 300), 1);
        let started = animator.action.as_ref().expect("the special plays");
        assert_eq!((started.clip.as_str(), started.time), ("burrow", 0.0));
        // 1.5 s in: burrow ended, its last (hidden) frame holds until emerge starts.
        run(&mut animator, &clips, input(0.0, Mode::Special, 300), 96);
        let (clip, time) = top(&animator, MonsterLayer::Base).unwrap();
        assert_eq!(clip, "burrow");
        assert!((time - 1.3).abs() < 1e-4, "{time}");
        // At the hit (128 ticks after the start) emerge shows its own hit time, 0.4 s.
        run(&mut animator, &clips, input(0.0, Mode::Special, 300), 32);
        let (clip, time) = top(&animator, MonsterLayer::Base).unwrap();
        assert_eq!(clip, "emerge");
        assert!((time - 0.4).abs() < 1e-3, "emerge at {time} s at the hit");
        // Recovery plays emerge out; a hit meanwhile does not cut it.
        run(
            &mut animator,
            &clips,
            input(0.0, Mode::SpecialRecover, 280),
            30,
        );
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "emerge");
        run(
            &mut animator,
            &clips,
            input(0.0, Mode::SpecialRecover, 280),
            60,
        );
        run(&mut animator, &clips, input(0.0, Mode::Chase, 280), 20);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "idle");
    }

    #[test]
    fn death_during_a_special_ends_it_with_the_death_clip() {
        let clips = burrower();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(0.0, Mode::Chase, 300), 2);
        run(&mut animator, &clips, input(0.0, Mode::Special, 300), 20);
        run(&mut animator, &clips, input(0.0, Mode::Special, 0), 20);
        assert_eq!(animator.special_seconds, None);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "death");
    }

    #[test]
    fn noticing_plays_notice_and_death_holds_its_last_frame() {
        let clips = rat();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(0.0, Mode::Idle, 25), 3);
        run(&mut animator, &clips, input(0.0, Mode::Notice, 25), 15);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "notice");
        // The chase starts at the notice's end: the run takes over.
        run(&mut animator, &clips, input(4.5, Mode::Chase, 25), 20);
        assert_eq!(top(&animator, MonsterLayer::Base).unwrap().0, "run");
        run(&mut animator, &clips, input(0.0, Mode::Chase, 0), 200);
        let (clip, time) = top(&animator, MonsterLayer::Base).unwrap();
        assert_eq!(clip, "death");
        assert!((time - 1.2).abs() < 1e-4, "held at {time}");
    }

    #[test]
    fn a_frozen_animator_holds_and_a_pose_shows_one_clip_alone() {
        let clips = rat();
        let mut animator = MonsterAnimator::default();
        run(&mut animator, &clips, input(4.5, Mode::Chase, 25), 10);
        animator.frozen = true;
        let before = animator.clone();
        run(&mut animator, &clips, input(4.5, Mode::Chase, 25), 10);
        assert_eq!(animator.layers, before.layers);
        animator.posed = Some(("bite".to_string(), 0.5));
        let list = animator.playback(&clips);
        assert_eq!(list.len(), 1);
        assert_eq!((list[0].clip.as_str(), list[0].time), ("bite", Some(0.5)));
    }
}
