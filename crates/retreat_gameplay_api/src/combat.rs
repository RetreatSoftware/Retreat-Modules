//! Crawler combat (phase 3): who fights whom, hits, death, blocking, pushed motion and the stamina
//! and mana pools. Unlike the arena's `DamageRequested` (players by id), a crawler hit names an
//! **entity**, because monsters are not players.
//!
//! | Type | Written by | Read by |
//! |---|---|---|
//! | [`CombatFaction`] (component, shared) | spawning modules (`crawler_health` gives players theirs, `monsters` theirs) | everyone who hits |
//! | [`HitRequested`] (message, `GameplaySystems::Act`) | melee, ranged, abilities, monsters | `crawler_health` |
//! | [`HitApplied`], [`CombatantDied`] (messages, `GameplaySystems::Damage`) | `crawler_health` | monsters, rewards, sounds |
//! | [`Guard`] (component, shared) | melee (a raised shield) | `crawler_health` |
//! | [`ForcedMotion`] (component, shared) | abilities (dash), later knockback | character movement |
//! | [`Vitals`] (component, shared) | `vitals` (pools, regeneration); spenders take from it with [`Vitals::try_spend_stamina`] / [`Vitals::try_spend_mana`] | movement, melee, ranged, abilities |
//!
//! Hits are judged only on the authoritative machine; `Entity` values in messages are valid only in
//! the tick they are written (messages are never stored).

use bevy::math::ops;
use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::AreaRules;

/// Which side a combatant is on.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum CombatFaction {
    Player,
    Monster,
}

impl NetState for CombatFaction {
    const ID: &'static str = "gameplay.faction";
}

/// Whether an attacker of `attacker` (`None`: the world) may hurt a target of `target` standing in
/// an area with `rules` (`None`: no areas, as in a map without them). Nobody is hurt in a safe area;
/// players hurt players only where the area allows PvP; monsters never hurt monsters; members of one
/// party (`same_party`, crawler phase 5) never hurt each other. Arrival protection is checked
/// beside it (`Protection`).
pub fn can_harm(
    attacker: Option<CombatFaction>,
    target: CombatFaction,
    rules: Option<&AreaRules>,
    same_party: bool,
) -> bool {
    if rules.is_some_and(|rules| rules.safe) {
        return false;
    }
    // Party members never hurt each other (decided with the user, crawler phase 5).
    if same_party {
        return false;
    }
    match (attacker, target) {
        (Some(CombatFaction::Player), CombatFaction::Player) => rules.is_none_or(|rules| rules.pvp),
        (Some(CombatFaction::Monster), CombatFaction::Monster) => false,
        _ => true,
    }
}

/// What kind of attack a hit is (sounds, later resistances).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum HitKind {
    Melee,
    Ranged,
    Spell,
}

/// "This attack touched `target`." Only `crawler_health` acts on it: it checks [`can_harm`], the
/// target's [`Guard`] and life, then applies it.
#[derive(Message, Debug, Clone, Copy, PartialEq)]
pub struct HitRequested {
    pub target: Entity,
    /// The attacker's entity (`None`: the world).
    pub attacker: Option<Entity>,
    /// Hit points, already scaled by the attacker's power.
    pub amount: u32,
    pub kind: HitKind,
    /// Where the attack came from (a guard blocks what comes from the front).
    pub from: Vec3,
}

/// A hit that was judged: `amount` hit points were taken (0 when blocked).
#[derive(Message, Debug, Clone, Copy, PartialEq)]
pub struct HitApplied {
    pub target: Entity,
    pub attacker: Option<Entity>,
    pub amount: u32,
    pub kind: HitKind,
    /// A raised guard stopped it.
    pub blocked: bool,
    /// Hit points left.
    pub remaining: u32,
}

/// A combatant lost its last hit point (once per death).
#[derive(Message, Debug, Clone, Copy, PartialEq)]
pub struct CombatantDied {
    pub victim: Entity,
    pub faction: CombatFaction,
    /// Who dealt the last hit, if anyone.
    pub killer: Option<Entity>,
    /// Where the victim was.
    pub position: Vec3,
}

/// A raised shield on a character (shared). While `raised`, hits from within `arc_degrees` of the
/// way the character looks are blocked (see [`guard_blocks`]).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct Guard {
    pub raised: bool,
    pub arc_degrees: f32,
    /// Stamina points one blocked hit costs; without that much stamina the hit goes through.
    pub stamina_per_block: u32,
}

impl NetState for Guard {
    const ID: &'static str = "gameplay.guard";
}

/// Whether a raised `guard` of a character at `position` looking along `yaw` (the contract's
/// [`crate::LookAngles`] yaw) stops a hit coming from `from`. A hit from the same spot counts as
/// from the front.
pub fn guard_blocks(guard: &Guard, position: Vec3, yaw: f32, from: Vec3) -> bool {
    if !guard.raised {
        return false;
    }
    let (forward, _) = crate::horizontal_axes(yaw);
    let toward = (from - position).with_y(0.0);
    let Some(toward) = toward.try_normalize() else {
        return true;
    };
    let half = (guard.arc_degrees.clamp(0.0, 360.0) / 2.0).to_radians();
    toward.dot(forward) >= ops::cos(half)
}

/// A push that moves a character regardless of its input (shared): `velocity` for `ticks_left`
/// more ticks. Character movement applies it and counts it down.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct ForcedMotion {
    pub velocity: Vec3,
    pub ticks_left: u32,
}

impl NetState for ForcedMotion {
    const ID: &'static str = "gameplay.forced_motion";
}

/// Thousandths in one point of stamina or mana: pools are whole numbers of thousandths, so every
/// machine computes the same values.
pub const MILLI: u32 = 1000;

/// A character's stamina (attacks, sprint, dodge) and mana (spells), on its body (shared). Kept by
/// the `vitals` module (maximums from `CharacterStats`, regeneration); spent by the modules that act.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Vitals {
    /// Thousandths of a point.
    pub stamina_milli: u32,
    pub stamina_max: u32,
    pub mana_milli: u32,
    pub mana_max: u32,
    /// Ticks before stamina regenerates again (spending restarts it).
    pub stamina_rest_ticks: u32,
}

impl NetState for Vitals {
    const ID: &'static str = "gameplay.vitals";
}

impl Vitals {
    /// Full pools.
    pub fn full(stamina_max: u32, mana_max: u32) -> Vitals {
        Vitals {
            stamina_milli: stamina_max * MILLI,
            stamina_max,
            mana_milli: mana_max * MILLI,
            mana_max,
            stamina_rest_ticks: 0,
        }
    }

    /// Whole points of stamina.
    pub fn stamina(&self) -> u32 {
        self.stamina_milli / MILLI
    }

    pub fn mana(&self) -> u32 {
        self.mana_milli / MILLI
    }

    /// Takes `milli` thousandths of stamina if there are that many; `rest_ticks` restarts the pause
    /// before regeneration. Spending 0 always succeeds.
    pub fn try_spend_stamina(&mut self, milli: u32, rest_ticks: u32) -> bool {
        if milli == 0 {
            return true;
        }
        if self.stamina_milli < milli {
            return false;
        }
        self.stamina_milli -= milli;
        self.stamina_rest_ticks = self.stamina_rest_ticks.max(rest_ticks);
        true
    }

    /// Takes up to `milli` thousandths (sprinting drains what is left); returns whether any was there.
    pub fn drain_stamina(&mut self, milli: u32, rest_ticks: u32) -> bool {
        if self.stamina_milli == 0 {
            return false;
        }
        self.stamina_milli = self.stamina_milli.saturating_sub(milli);
        self.stamina_rest_ticks = self.stamina_rest_ticks.max(rest_ticks);
        true
    }

    /// Takes `milli` thousandths of mana if there are that many.
    pub fn try_spend_mana(&mut self, milli: u32) -> bool {
        if self.mana_milli < milli {
            return false;
        }
        self.mana_milli -= milli;
        true
    }

    /// New maximums: the current values keep their distance to the top (a stronger character
    /// does not start empty), never below 0 or above the new top.
    pub fn set_maximums(&mut self, stamina_max: u32, mana_max: u32) {
        let grow = |current: u32, old: u32, new: u32| {
            let missing = (old * MILLI).saturating_sub(current);
            (new * MILLI).saturating_sub(missing)
        };
        self.stamina_milli = grow(self.stamina_milli, self.stamina_max, stamina_max);
        self.mana_milli = grow(self.mana_milli, self.mana_max, mana_max);
        self.stamina_max = stamina_max;
        self.mana_max = mana_max;
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn rules(safe: bool, pvp: bool) -> AreaRules {
        AreaRules {
            safe,
            pvp,
            tier: 1,
            max_entry_level: None,
        }
    }

    #[test]
    fn who_may_hurt_whom() {
        use CombatFaction::{Monster, Player};
        let dungeon = rules(false, true);
        let calm = rules(false, false);
        let city = rules(true, false);
        assert!(can_harm(Some(Player), Monster, Some(&dungeon), false));
        assert!(can_harm(Some(Monster), Player, Some(&calm), false));
        assert!(can_harm(Some(Player), Player, Some(&dungeon), false));
        assert!(!can_harm(Some(Player), Player, Some(&calm), false));
        assert!(!can_harm(Some(Monster), Monster, Some(&dungeon), false));
        assert!(!can_harm(Some(Player), Monster, Some(&city), false));
        assert!(!can_harm(None, Player, Some(&city), false));
        assert!(can_harm(Some(Player), Player, None, false));
        assert!(!can_harm(Some(Player), Player, Some(&dungeon), true));
        assert!(can_harm(Some(Player), Monster, Some(&dungeon), false));
    }

    #[test]
    fn a_guard_blocks_only_the_front() {
        let guard = Guard {
            raised: true,
            arc_degrees: 120.0,
            stamina_per_block: 5,
        };
        // Yaw 0 looks along -Z.
        assert!(guard_blocks(
            &guard,
            Vec3::ZERO,
            0.0,
            Vec3::new(0.0, 0.0, -3.0)
        ));
        assert!(guard_blocks(
            &guard,
            Vec3::ZERO,
            0.0,
            Vec3::new(1.5, 1.0, -2.0)
        ));
        assert!(!guard_blocks(
            &guard,
            Vec3::ZERO,
            0.0,
            Vec3::new(3.0, 0.0, 0.5)
        ));
        assert!(!guard_blocks(
            &guard,
            Vec3::ZERO,
            0.0,
            Vec3::new(0.0, 0.0, 3.0)
        ));
        let lowered = Guard {
            raised: false,
            ..guard
        };
        assert!(!guard_blocks(
            &lowered,
            Vec3::ZERO,
            0.0,
            Vec3::new(0.0, 0.0, -3.0)
        ));
    }

    #[test]
    fn pools_spend_only_what_they_have_and_keep_their_gap_on_new_maximums() {
        let mut vitals = Vitals::full(100, 50);
        assert!(vitals.try_spend_stamina(30 * MILLI, 10));
        assert_eq!(vitals.stamina(), 70);
        assert_eq!(vitals.stamina_rest_ticks, 10);
        assert!(!vitals.try_spend_stamina(80 * MILLI, 10));
        assert_eq!(vitals.stamina(), 70);
        assert!(vitals.try_spend_mana(50 * MILLI));
        assert!(!vitals.try_spend_mana(1));
        vitals.set_maximums(120, 60);
        assert_eq!((vitals.stamina(), vitals.mana()), (90, 10));
        vitals.set_maximums(20, 5);
        assert_eq!((vitals.stamina(), vitals.mana()), (0, 0));
        assert!(!vitals.drain_stamina(5, 1));
    }
}

/// Whether a character is sprinting now (shared). Written by character movement every tick
/// (sprint held, moving, stamina left, not cancelled); for readers such as a HUD.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Sprinting(pub bool);

impl NetState for Sprinting {
    const ID: &'static str = "gameplay.sprinting";
}

/// "Stop sprinting" (shared, a one-tick request; decided with the user 2026-11-28: starting any
/// attack or class ability cancels the sprint and the attack happens). Inserted by the weapon and
/// ability modules when an attack or ability starts; character movement takes it away and ends the
/// sprint until the sprint button is let go and pressed again.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct StopSprint;

impl NetState for StopSprint {
    const ID: &'static str = "gameplay.stop_sprint";
}

/// A character slowed by its own attack (shared; decided with the user 2026-11-28: movement is
/// slowed during swings and while drawing a bow). Written by the weapon modules when an attack
/// starts, counted down and applied by character movement: the walking speed is `speed_percent` of
/// normal for `ticks_left` more ticks, and there is no sprint meanwhile.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct AttackSlow {
    pub ticks_left: u32,
    pub speed_percent: u32,
}

impl NetState for AttackSlow {
    const ID: &'static str = "gameplay.attack_slow";
}

/// A character reeling from a hit (shared; the user's rule 2026-12-09: the player's hit reaction
/// cancels everything else and nothing new starts during it). Written by the health module where
/// the game is decided when a hit takes hit points from a player and counted down by it on every
/// machine. While [`HitStun::active`]: no moving, steering, jumping, dodging or sprinting
/// (character movement holds the body still, a dash or forced motion in progress ends), no
/// attack, guard or ability may start (each module refuses it) and a raised guard drops. A hit
/// during a stun starts it again in full.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct HitStun {
    pub ticks_left: u32,
}

impl NetState for HitStun {
    const ID: &'static str = "gameplay.hit_stun";
}

impl HitStun {
    /// Whether the stun still holds.
    pub fn active(&self) -> bool {
        self.ticks_left > 0
    }
}

/// Whether a body with this (maybe absent) [`HitStun`] is stunned now.
pub fn is_stunned(stun: Option<&HitStun>) -> bool {
    stun.is_some_and(HitStun::active)
}
