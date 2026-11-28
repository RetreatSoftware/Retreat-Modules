//! Character stats (crawler plan phase 3, decided with the user 2026-11-28): strength, agility,
//! intelligence and vitality. Players never assign points: every level adds fixed gains, a class
//! adds its own per level, gear adds its stat affixes and abilities add buffs.
//!
//! The one rule is the pure [`derive_stats`]; its numbers ([`StatRules`]) belong to the module that
//! computes stats (`progression`), which writes the result as [`CharacterStats`] on the body. Every
//! other module reads only [`CharacterStats`]: health takes its maximum, vitals their pools, weapons
//! and abilities their power. A body without it uses each module's own defaults.
//!
//! **Gear stats:** an affix whose id is a stat id ([`StatKind::id`]: `strength`, `agility`,
//! `intelligence`, `vitality`) adds its value to that stat while the item is equipped
//! ([`gear_stats`]). Other affixes are only text for now.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::GridItem;

/// One of the four stats.
#[derive(Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
pub enum StatKind {
    Strength,
    Agility,
    Intelligence,
    Vitality,
}

impl StatKind {
    pub const ALL: [StatKind; 4] = [
        StatKind::Strength,
        StatKind::Agility,
        StatKind::Intelligence,
        StatKind::Vitality,
    ];

    /// The id used by affixes and data (`strength`).
    pub fn id(self) -> &'static str {
        match self {
            StatKind::Strength => "strength",
            StatKind::Agility => "agility",
            StatKind::Intelligence => "intelligence",
            StatKind::Vitality => "vitality",
        }
    }

    /// Short name players read (`STR`).
    pub fn short(self) -> &'static str {
        match self {
            StatKind::Strength => "STR",
            StatKind::Agility => "AGI",
            StatKind::Intelligence => "INT",
            StatKind::Vitality => "VIT",
        }
    }

    /// The stat an affix id adds to, if it is one.
    pub fn from_id(id: &str) -> Option<StatKind> {
        Self::ALL.into_iter().find(|kind| kind.id() == id)
    }
}

/// The four numbers (may be negative while summing; [`derive_stats`] floors the total at 0).
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct Stats {
    pub strength: i32,
    pub agility: i32,
    pub intelligence: i32,
    pub vitality: i32,
}

impl Stats {
    pub const fn new(strength: i32, agility: i32, intelligence: i32, vitality: i32) -> Stats {
        Stats {
            strength,
            agility,
            intelligence,
            vitality,
        }
    }

    pub fn get(&self, kind: StatKind) -> i32 {
        match kind {
            StatKind::Strength => self.strength,
            StatKind::Agility => self.agility,
            StatKind::Intelligence => self.intelligence,
            StatKind::Vitality => self.vitality,
        }
    }

    pub fn add(&mut self, kind: StatKind, amount: i32) {
        let value = match kind {
            StatKind::Strength => &mut self.strength,
            StatKind::Agility => &mut self.agility,
            StatKind::Intelligence => &mut self.intelligence,
            StatKind::Vitality => &mut self.vitality,
        };
        *value = value.saturating_add(amount);
    }

    pub fn plus(mut self, other: Stats) -> Stats {
        for kind in StatKind::ALL {
            self.add(kind, other.get(kind));
        }
        self
    }

    pub fn times(self, factor: i32) -> Stats {
        Stats::new(
            self.strength.saturating_mul(factor),
            self.agility.saturating_mul(factor),
            self.intelligence.saturating_mul(factor),
            self.vitality.saturating_mul(factor),
        )
    }

    /// `STR 5  AGI 3  INT 2  VIT 4`.
    pub fn describe(&self) -> String {
        StatKind::ALL
            .iter()
            .map(|kind| format!("{} {}", kind.short(), self.get(*kind)))
            .collect::<Vec<_>>()
            .join("  ")
    }
}

/// The stat affixes of `items` added up (pass the equipped items).
pub fn gear_stats<'a>(items: impl IntoIterator<Item = &'a GridItem>) -> Stats {
    let mut total = Stats::default();
    for item in items {
        for affix in &item.affixes {
            if let Some(kind) = StatKind::from_id(&affix.affix) {
                total.add(kind, affix.value);
            }
        }
    }
    total
}

/// The numbers of [`derive_stats`] (held by the module that computes stats; the game's
/// placeholders).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct StatRules {
    /// Stats at level 1, before class, gear and buffs.
    pub base: Stats,
    /// Added for every level above 1, to every character.
    pub per_level: Stats,
    pub base_health: u32,
    pub health_per_vitality: u32,
    pub base_stamina: u32,
    pub stamina_per_agility: u32,
    pub base_mana: u32,
    pub mana_per_intelligence: u32,
    /// Percent of damage added per point: melee by strength, bows by agility, spells and staffs by
    /// intelligence.
    pub power_percent_per_point: u32,
}

/// What a character's stats come to (on its body; shared, so other players see a level's worth).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct CharacterStats {
    /// The totals (none below 0).
    pub stats: Stats,
    pub max_health: u32,
    pub max_stamina: u32,
    pub max_mana: u32,
    /// Damage in percent of a weapon's or ability's own number (100: unchanged).
    pub melee_power: u32,
    pub ranged_power: u32,
    pub spell_power: u32,
}

impl NetState for CharacterStats {
    const ID: &'static str = "gameplay.character_stats";
}

/// The stats of a character of `level` (at least 1) whose class adds `class_per_level` for every
/// level (none for the Adventurer phase), wearing `gear` (see [`gear_stats`]) and buffed by `buffs`.
pub fn derive_stats(
    rules: &StatRules,
    level: u32,
    class_per_level: Stats,
    gear: Stats,
    buffs: Stats,
) -> CharacterStats {
    let levels_above_one = level.max(1) as i32 - 1;
    let mut total = rules
        .base
        .plus(rules.per_level.times(levels_above_one))
        .plus(class_per_level.times(level.max(1) as i32))
        .plus(gear)
        .plus(buffs);
    for kind in StatKind::ALL {
        let value = total.get(kind);
        if value < 0 {
            total.add(kind, -value);
        }
    }
    let points = |value: i32| value.max(0) as u32;
    let power = |value: i32| 100 + points(value) * rules.power_percent_per_point;
    CharacterStats {
        stats: total,
        max_health: (rules.base_health + points(total.vitality) * rules.health_per_vitality).max(1),
        max_stamina: rules.base_stamina + points(total.agility) * rules.stamina_per_agility,
        max_mana: rules.base_mana + points(total.intelligence) * rules.mana_per_intelligence,
        melee_power: power(total.strength),
        ranged_power: power(total.agility),
        spell_power: power(total.intelligence),
    }
}

/// `damage` scaled by a power in percent (rounded down, at least 1 for any damage above 0).
pub fn scaled_damage(damage: u32, power_percent: u32) -> u32 {
    if damage == 0 {
        return 0;
    }
    ((u64::from(damage) * u64::from(power_percent) / 100) as u32).max(1)
}

/// One temporary stat change (from an ability).
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Buff {
    /// The ability that gave it (one buff per ability: casting again renews it).
    pub ability: String,
    pub stat: StatKind,
    pub amount: i32,
    pub ticks_left: u32,
}

/// The buffs on a character (on its body; shared). Written by `abilities`, read by whoever
/// computes stats.
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct ActiveBuffs(pub Vec<Buff>);

impl NetState for ActiveBuffs {
    const ID: &'static str = "gameplay.active_buffs";
}

impl ActiveBuffs {
    /// What the buffs add.
    pub fn stats(&self) -> Stats {
        let mut total = Stats::default();
        for buff in &self.0 {
            total.add(buff.stat, buff.amount);
        }
        total
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{ItemUid, RolledAffix};

    fn rules() -> StatRules {
        StatRules {
            base: Stats::new(5, 5, 5, 5),
            per_level: Stats::new(1, 1, 1, 1),
            base_health: 50,
            health_per_vitality: 10,
            base_stamina: 50,
            stamina_per_agility: 5,
            base_mana: 20,
            mana_per_intelligence: 5,
            power_percent_per_point: 2,
        }
    }

    #[test]
    fn levels_class_gear_and_buffs_add_up() {
        let stats = derive_stats(
            &rules(),
            10,
            Stats::new(2, 0, 0, 1),
            Stats::new(3, 0, 0, 0),
            Stats::new(0, 0, 4, 0),
        );
        // 5 + 9 levels + 2 per level of class x 10 + 3 gear.
        assert_eq!(stats.stats, Stats::new(37, 14, 18, 24));
        assert_eq!(stats.max_health, 50 + 24 * 10);
        assert_eq!(stats.max_stamina, 50 + 14 * 5);
        assert_eq!(stats.max_mana, 20 + 18 * 5);
        assert_eq!(stats.melee_power, 100 + 37 * 2);
        assert_eq!(scaled_damage(10, stats.melee_power), 17);
    }

    #[test]
    fn negative_totals_stop_at_zero() {
        let stats = derive_stats(
            &rules(),
            1,
            Stats::default(),
            Stats::new(-50, 0, 0, 0),
            Stats::default(),
        );
        assert_eq!(stats.stats.strength, 0);
        assert_eq!(stats.melee_power, 100);
    }

    #[test]
    fn only_stat_affixes_count_as_gear_stats() {
        let item = GridItem {
            uid: ItemUid(1),
            base: "ring".to_string(),
            rarity: "rare".to_string(),
            affixes: vec![
                RolledAffix {
                    affix: "strength".to_string(),
                    value: 4,
                },
                RolledAffix {
                    affix: "speed".to_string(),
                    value: 9,
                },
            ],
            level_requirement: 1,
            quantity: 1,
            size: UVec2::ONE,
        };
        assert_eq!(gear_stats([&item, &item]), Stats::new(8, 0, 0, 0));
        assert_eq!(
            Stats::new(1, 2, 3, 4).describe(),
            "STR 1  AGI 2  INT 3  VIT 4"
        );
    }
}
