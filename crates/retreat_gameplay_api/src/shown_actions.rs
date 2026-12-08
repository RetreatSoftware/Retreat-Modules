//! What a character visibly does, so every machine can animate it (crawler player character,
//! 2026-12-01). Equipment, attacks and dodges are otherwise private to their owner or kept in
//! module types other modules may not read; this is their small public projection.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::WeaponStyle;

/// How an ability looks when it is used.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub enum AbilityLook {
    /// Something thrown or struck at others (a bolt, a burst, a wide strike, a dash).
    #[default]
    Cast,
    /// Something done to oneself (a heal, a stat buff).
    Buff,
}

/// On a playing character (shared, replicated to everyone who sees it; a few bytes, sent only
/// when it changes). Each field has exactly one writer, named on it; readers (the character's
/// looks) start an animation when a count rises. Counts only grow; a reader keeps the last count
/// it saw.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Serialize, Deserialize)]
pub struct ShownActions {
    /// `equipment` (where the game is decided): the main hand's weapon style, `None` for bare
    /// hands.
    pub main_hand: Option<WeaponStyle>,
    /// `equipment`: a shield in the off hand.
    pub shield: bool,
    /// `melee` and `ranged`: attacks started so far.
    pub attacks: u32,
    /// `melee` and `ranged`: the last attack's weapon style (`None`: bare hands).
    pub attack_style: Option<WeaponStyle>,
    /// `melee` and `ranged`: how long the last attack takes (its weapon's attack time), in
    /// thousandths of a second.
    pub attack_millis: u32,
    /// `melee`: the last attack's combo step (0 the opening one; always 0 for `ranged`).
    pub attack_step: u32,
    /// `melee`: the last attack's wind-up (to its hit) and its longest recovery, in thousandths of
    /// a second; 0 when the clip plays at one rate over `attack_millis` (`ranged`). A chained
    /// step cuts the recovery short by starting the next attack.
    pub attack_windup_millis: u32,
    pub attack_recover_millis: u32,
    /// `abilities`: abilities used so far.
    pub abilities: u32,
    /// `abilities`: how the last one looks.
    pub ability: AbilityLook,
    /// `character_movement`: dodges (dashes) started so far.
    pub dodges: u32,
    /// `character_movement`: the last dodge's direction relative to where the character looked
    /// (x to its right, y forward; unit length or zero).
    pub dodge_direction: Vec2,
}

impl NetState for ShownActions {
    const ID: &'static str = "gameplay.shown_actions";
    /// 2: `attack_step`, `attack_windup_millis`, `attack_recover_millis` (the melee combo,
    /// 2026-12-08).
    const VERSION: u8 = 2;
}

impl ShownActions {
    /// Counts an attack of `style` that takes `seconds`.
    pub fn count_attack(&mut self, style: Option<WeaponStyle>, seconds: f32) {
        self.attacks = self.attacks.wrapping_add(1);
        self.attack_style = style;
        self.attack_millis = millis(seconds);
        self.attack_step = 0;
        self.attack_windup_millis = 0;
        self.attack_recover_millis = 0;
    }

    /// Counts combo step `step` of a melee attack of `style`: its wind-up to the hit and its
    /// longest recovery (the clip's part before the hit plays over the wind-up, the rest over the
    /// recovery).
    pub fn count_combo_attack(
        &mut self,
        style: Option<WeaponStyle>,
        step: u32,
        windup_seconds: f32,
        recover_seconds: f32,
    ) {
        self.count_attack(style, windup_seconds + recover_seconds);
        self.attack_step = step;
        self.attack_windup_millis = millis(windup_seconds);
        self.attack_recover_millis = millis(recover_seconds);
    }
}

fn millis(seconds: f32) -> u32 {
    (seconds.max(0.0) * 1000.0).round() as u32
}

/// Changes `body`'s [`ShownActions`] (adding it at the default first), for a writer that holds
/// the `World` (a command).
pub fn change_shown_actions(
    world: &mut World,
    body: Entity,
    change: impl FnOnce(&mut ShownActions),
) {
    let mut shown = world.get::<ShownActions>(body).copied().unwrap_or_default();
    let before = shown;
    change(&mut shown);
    if world.get::<ShownActions>(body).is_none() || shown != before {
        world.entity_mut(body).insert(shown);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_attack_rises_the_count_and_keeps_its_style_and_length() {
        let mut shown = ShownActions::default();
        shown.count_attack(Some(WeaponStyle::TwoHanded), 0.9);
        assert_eq!(shown.attacks, 1);
        assert_eq!(shown.attack_style, Some(WeaponStyle::TwoHanded));
        assert_eq!(shown.attack_millis, 900);
        shown.count_attack(None, 0.6);
        assert_eq!(
            (shown.attacks, shown.attack_style, shown.attack_millis),
            (2, None, 600)
        );
    }

    #[test]
    fn a_combo_step_keeps_its_wind_up_and_recovery_and_a_shot_clears_them() {
        let mut shown = ShownActions::default();
        shown.count_combo_attack(Some(WeaponStyle::OneHanded), 2, 0.08, 0.36);
        assert_eq!(
            (
                shown.attacks,
                shown.attack_step,
                shown.attack_windup_millis,
                shown.attack_recover_millis,
                shown.attack_millis
            ),
            (1, 2, 80, 360, 440)
        );
        shown.count_attack(Some(WeaponStyle::Bow), 0.7);
        assert_eq!(
            (
                shown.attack_step,
                shown.attack_windup_millis,
                shown.attack_recover_millis
            ),
            (0, 0, 0)
        );
    }

    #[test]
    fn changing_adds_the_component_once() {
        let mut world = World::new();
        let body = world.spawn_empty().id();
        change_shown_actions(&mut world, body, |shown| shown.dodges += 1);
        assert_eq!(world.get::<ShownActions>(body).unwrap().dodges, 1);
    }
}
