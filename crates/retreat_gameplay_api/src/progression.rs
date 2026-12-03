//! Progression (crawler plan phase 3): experience, levels, classes and abilities as game data.
//!
//! Decided with the user: an Adventurer phase (no class) before level 10; a class is chosen at 10
//! and gives its first ability; more abilities come at 15, 20 and 25; levels 30 and 60 exist as data
//! but are off. Every refill of a dungeon chest and every monster kill gives experience.
//!
//! | Type | Written by | Read by |
//! |---|---|---|
//! | [`XpAwarded`] (message, `GameplaySystems::Rewards`) | monsters, dungeon chests | progression (in `GameplaySystems::Progress`) |
//! | [`CharacterProgress`] (component, shared, on the body) | progression | HUDs, abilities |
//! | [`KnownAbilities`] (component, shared) | progression | abilities |
//! | [`ClassCatalog`], [`AbilityCatalog`] (resources) | the game (placeholder data) | progression, abilities |
//!
//! Level and class survive death (they are saved by progression with the character).

use bevy::prelude::*;
use retreat_engine_api::InputActions;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::{StatKind, Stats};

/// Where experience came from.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum XpSource {
    Monster,
    Chest,
    /// A test button.
    Test,
}

/// "Give `amount` experience to the character whose body is `body`." Authoritative machine only.
#[derive(Message, Debug, Clone, Copy, PartialEq, Eq)]
pub struct XpAwarded {
    pub body: Entity,
    pub amount: u32,
    pub source: XpSource,
}

/// A character's level, experience and class (on its body; shared).
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct CharacterProgress {
    pub level: u32,
    /// Experience gathered towards the next level.
    pub xp: u32,
    /// Experience the next level needs (0 at the highest level).
    pub xp_to_next: u32,
    /// [`ClassDef::id`]; `None` in the Adventurer phase.
    pub class: Option<String>,
}

impl NetState for CharacterProgress {
    const ID: &'static str = "gameplay.character_progress";
}

/// The abilities a character can use now, in the order they were learned (on its body; shared).
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct KnownAbilities(pub Vec<String>);

impl NetState for KnownAbilities {
    const ID: &'static str = "gameplay.known_abilities";
}

/// How many ability keys a character has (1 to this): the abilities module's keys and the HUD's
/// ability bar read this one number.
pub const ABILITY_KEY_COUNT: usize = 4;

/// What a HUD writes before each ability: the key bound to its input action (`ability_<slot>`) as
/// the player set it, or the slot number when no such action is registered. One per slot.
pub fn ability_key_labels(actions: Option<&InputActions>) -> Vec<String> {
    (1..=ABILITY_KEY_COUNT)
        .map(|slot| {
            let id = format!("ability_{slot}");
            match actions {
                Some(actions) if actions.contains(&id) => actions.key_label(&id),
                _ => slot.to_string(),
            }
        })
        .collect()
}

/// The cooldowns running on a character (shared, on its body; moved here from `abilities` in
/// phase 4 so a HUD can show them): (ability id, ticks left), sorted by id, and the casts so far.
/// Kept by the `abilities` module.
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct AbilityCooldowns {
    pub cooldowns: Vec<(String, u32)>,
    pub casts: u32,
}

impl NetState for AbilityCooldowns {
    const ID: &'static str = "gameplay.ability_cooldowns";
}

impl AbilityCooldowns {
    /// Ticks until `ability` may be cast again (0: ready).
    pub fn cooldown(&self, ability: &str) -> u32 {
        self.cooldowns
            .iter()
            .find(|(id, _)| id == ability)
            .map_or(0, |(_, ticks)| *ticks)
    }

    /// Starts `ability`'s cooldown.
    pub fn start(&mut self, ability: &str, ticks: u32) {
        self.cooldowns.retain(|(id, _)| id != ability);
        if ticks > 0 {
            self.cooldowns.push((ability.to_string(), ticks));
            self.cooldowns.sort();
        }
    }

    /// One tick of every cooldown; finished ones leave the list.
    pub fn advance(&mut self) {
        for (_, ticks) in &mut self.cooldowns {
            *ticks = ticks.saturating_sub(1);
        }
        self.cooldowns.retain(|(_, ticks)| *ticks > 0);
    }
}

/// An ability a class learns at a level.
#[derive(Debug, Clone, PartialEq)]
pub struct ClassAbility {
    pub level: u32,
    /// [`AbilityDef::id`].
    pub ability: String,
    /// Off: listed as data but not learned yet (the user's levels 30 and 60).
    pub enabled: bool,
}

/// A class (game data).
#[derive(Debug, Clone, PartialEq)]
pub struct ClassDef {
    /// Stable id, one word; saved with the character.
    pub id: String,
    pub name: String,
    /// Stats the class adds for every level of the character.
    pub per_level: Stats,
    pub abilities: Vec<ClassAbility>,
}

/// Every class of a game, and when a class is chosen.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct ClassCatalog {
    /// The level from which a character may (and is asked to) choose a class (the user's 10).
    pub choose_at_level: u32,
    pub classes: Vec<ClassDef>,
}

impl ClassCatalog {
    pub fn class(&self, id: &str) -> Option<&ClassDef> {
        self.classes.iter().find(|class| class.id == id)
    }

    /// Every problem of the data, checked against `abilities` (empty when it is valid).
    pub fn problems(&self, abilities: &AbilityCatalog) -> Vec<String> {
        let mut problems = Vec::new();
        for (index, class) in self.classes.iter().enumerate() {
            if !crate::grid_item::is_word(&class.id) {
                problems.push(format!(
                    "class id `{}` must be lowercase letters, digits and `_`",
                    class.id
                ));
            }
            if self.classes[..index]
                .iter()
                .any(|other| other.id == class.id)
            {
                problems.push(format!("class id `{}` is used twice", class.id));
            }
            for learned in &class.abilities {
                if abilities.ability(&learned.ability).is_none() {
                    problems.push(format!(
                        "class `{}` learns unknown ability `{}`",
                        class.id, learned.ability
                    ));
                }
                if learned.level < self.choose_at_level {
                    problems.push(format!(
                        "class `{}` learns `{}` at level {}, before a class is chosen ({})",
                        class.id, learned.ability, learned.level, self.choose_at_level
                    ));
                }
            }
        }
        problems
    }
}

/// What an ability does (generic effects; the numbers are game data).
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum AbilityEffect {
    /// A wide swing in front (melee power).
    Strike {
        arc_degrees: f32,
        reach: f32,
        damage: u32,
    },
    /// Hurts everything around the caster (spell power).
    Burst { radius: f32, damage: u32 },
    /// A flying bolt where the caster aims (spell power).
    Bolt {
        speed: f32,
        range: f32,
        radius: f32,
        damage: u32,
    },
    /// Restores the caster's hit points (spell power).
    Heal { amount: u32 },
    /// Raises a stat of the caster for a while.
    Buff {
        stat: StatKind,
        amount: i32,
        seconds: f32,
    },
    /// Throws the caster forward where it looks.
    Dash { speed: f32, seconds: f32 },
}

/// An ability (game data).
#[derive(Debug, Clone, PartialEq)]
pub struct AbilityDef {
    /// Stable id, one word.
    pub id: String,
    pub name: String,
    pub mana: u32,
    pub stamina: u32,
    pub cooldown_seconds: f32,
    pub effect: AbilityEffect,
}

/// Every ability of a game.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct AbilityCatalog {
    pub abilities: Vec<AbilityDef>,
}

impl AbilityCatalog {
    pub fn ability(&self, id: &str) -> Option<&AbilityDef> {
        self.abilities.iter().find(|ability| ability.id == id)
    }

    /// Every problem of the data (empty when it is valid).
    pub fn problems(&self) -> Vec<String> {
        let mut problems = Vec::new();
        for (index, ability) in self.abilities.iter().enumerate() {
            if !crate::grid_item::is_word(&ability.id) {
                problems.push(format!(
                    "ability id `{}` must be lowercase letters, digits and `_`",
                    ability.id
                ));
            }
            if self.abilities[..index]
                .iter()
                .any(|other| other.id == ability.id)
            {
                problems.push(format!("ability id `{}` is used twice", ability.id));
            }
            if !(ability.cooldown_seconds.is_finite() && ability.cooldown_seconds >= 0.0) {
                problems.push(format!(
                    "ability `{}` needs a cooldown of 0 seconds or more",
                    ability.id
                ));
            }
        }
        problems
    }
}

/// The abilities a character of `class` knows at `level`: the enabled ones of its level or below,
/// in the order of their levels (then as listed).
pub fn unlocked_abilities(class: &ClassDef, level: u32) -> Vec<String> {
    let mut learned: Vec<&ClassAbility> = class
        .abilities
        .iter()
        .filter(|ability| ability.enabled && ability.level <= level)
        .collect();
    learned.sort_by_key(|ability| ability.level);
    learned
        .into_iter()
        .map(|ability| ability.ability.clone())
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn abilities() -> AbilityCatalog {
        let ability = |id: &str| AbilityDef {
            id: id.to_string(),
            name: id.to_string(),
            mana: 0,
            stamina: 10,
            cooldown_seconds: 5.0,
            effect: AbilityEffect::Heal { amount: 5 },
        };
        AbilityCatalog {
            abilities: vec![ability("cleave"), ability("rally"), ability("storm")],
        }
    }

    fn class() -> ClassDef {
        let learn = |level, ability: &str, enabled| ClassAbility {
            level,
            ability: ability.to_string(),
            enabled,
        };
        ClassDef {
            id: "warrior".to_string(),
            name: "Warrior".to_string(),
            per_level: Stats::new(1, 0, 0, 1),
            abilities: vec![
                learn(15, "rally", true),
                learn(10, "cleave", true),
                learn(30, "storm", false),
            ],
        }
    }

    #[test]
    fn abilities_unlock_by_level_and_disabled_ones_never() {
        assert!(unlocked_abilities(&class(), 9).is_empty());
        assert_eq!(unlocked_abilities(&class(), 10), ["cleave"]);
        assert_eq!(unlocked_abilities(&class(), 60), ["cleave", "rally"]);
    }

    #[test]
    fn class_data_problems_name_what_is_wrong() {
        let catalog = ClassCatalog {
            choose_at_level: 10,
            classes: vec![class()],
        };
        assert!(catalog.problems(&abilities()).is_empty());
        let mut bad = catalog.clone();
        bad.classes[0].abilities[0].ability = "nothing".to_string();
        bad.classes[0].abilities[1].level = 5;
        let problems = bad.problems(&abilities()).join("\n");
        assert!(problems.contains("unknown ability `nothing`"), "{problems}");
        assert!(problems.contains("before a class is chosen"), "{problems}");
    }
}
