//! World loot (crawler plan phase 3): loot tables, and loot piles that lie in the world for any
//! player to open and take from (a monster's drop, a dungeon chest; later a corpse).
//!
//! **Tables** ([`LootTables`], game data): how many items of which bases and how much gold a table
//! gives; [`roll_loot`] rolls one with the contract's item rolls.
//!
//! **Piles.** A pile is a bodyless entity `loot_<name>` with a [`LootPile`] (shared: title, item
//! count, who has it open) and the engine's `NetPose` (where it is), plus [`LootPileContents`] on
//! the authoritative machine only (the items themselves: not replicated, so nobody sees them before
//! opening, and no size limit). The module that makes a pile owns its life (a monster's drop goes
//! when empty or old, a chest refills); the `world_loot` module lets a player open the nearest pile
//! within reach: the items appear in that player's container `loot/<character>` (kind
//! [`crate::ContainerKind::Loot`]), from which they are dragged into the bag like any move (atomic,
//! saved), and the contents follow the container while it is open. One player has a pile open at
//! a time. [`LootPileOpened`] tells the pile's owner (a chest gives XP on it). A pile with a
//! [`LootPileRecord`] (a corpse, phase 4) keeps its items in that record instead: the window saves
//! there, so nothing is lost or doubled by a crash.

use bevy::prelude::*;
use retreat_engine_api::{NetPose, NetState};
use serde::{Deserialize, Serialize};

use crate::{
    CharacterId, Dice, GridItem, GridItemCatalog, ItemUid, between, pick_rarity, roll_item,
};

/// A loot table (game data).
#[derive(Debug, Clone, PartialEq)]
pub struct LootTable {
    /// Stable id, one word.
    pub id: String,
    /// How many items (inclusive).
    pub items: (u32, u32),
    /// How much gold (inclusive; 0 for none).
    pub gold: (u32, u32),
    /// The bases items are rolled from (empty: every rollable base).
    pub bases: Vec<String>,
}

/// Every loot table of a game, and the base gold is made of.
#[derive(Resource, Debug, Clone, Default, PartialEq)]
pub struct LootTables {
    pub tables: Vec<LootTable>,
    /// The stackable base dropped as gold (`gold`).
    pub gold_base: String,
}

impl LootTables {
    pub fn table(&self, id: &str) -> Option<&LootTable> {
        self.tables.iter().find(|table| table.id == id)
    }

    /// Every problem of the tables against the item data (empty when valid).
    pub fn problems(&self, catalog: &GridItemCatalog) -> Vec<String> {
        let mut problems = Vec::new();
        for (index, table) in self.tables.iter().enumerate() {
            if self.tables[..index]
                .iter()
                .any(|other| other.id == table.id)
            {
                problems.push(format!("loot table `{}` is listed twice", table.id));
            }
            if table.items.0 > table.items.1 || table.gold.0 > table.gold.1 {
                problems.push(format!(
                    "loot table `{}` has a minimum above its maximum",
                    table.id
                ));
            }
            for base in &table.bases {
                if catalog.base(base).is_none() {
                    problems.push(format!(
                        "loot table `{}` lists unknown item base `{base}`",
                        table.id
                    ));
                }
            }
            if table.gold.1 > 0 && catalog.base(&self.gold_base).is_none() {
                problems.push(format!(
                    "loot table `{}` gives gold but the gold base `{}` is not an item base",
                    table.id, self.gold_base
                ));
            }
        }
        problems
    }
}

/// Rolls `table` at `item_level`: its items (uids 0, for whoever stores them to give) and its gold
/// as stacks of the gold base (each at most the base's stack size).
pub fn roll_loot(
    catalog: &GridItemCatalog,
    tables: &LootTables,
    table: &LootTable,
    item_level: u32,
    dice: &mut impl Dice,
) -> Vec<GridItem> {
    let mut items = Vec::new();
    let count = between(dice, i64::from(table.items.0), i64::from(table.items.1)) as u32;
    let bases: Vec<&crate::ItemBase> = if table.bases.is_empty() {
        catalog.bases.iter().filter(|base| base.rollable).collect()
    } else {
        table
            .bases
            .iter()
            .filter_map(|id| catalog.base(id))
            .collect()
    };
    for _ in 0..count {
        if bases.is_empty() {
            break;
        }
        let base = bases[dice.below(bases.len() as u64) as usize];
        let Some(rarity) = pick_rarity(&catalog.rarities, dice) else {
            break;
        };
        items.push(roll_item(catalog, base, rarity, item_level, dice));
    }
    let gold = between(dice, i64::from(table.gold.0), i64::from(table.gold.1)) as u32;
    if gold > 0
        && let Some(base) = catalog.base(&tables.gold_base)
    {
        let rarity = catalog
            .rarities
            .first()
            .map_or(String::new(), |rarity| rarity.id.clone());
        let mut left = gold;
        while left > 0 {
            let quantity = left.min(base.max_stack.max(1));
            left -= quantity;
            items.push(GridItem {
                uid: ItemUid(0),
                base: base.id.clone(),
                rarity: rarity.clone(),
                affixes: Vec::new(),
                level_requirement: 0,
                quantity,
                size: base.size,
            });
        }
    }
    items
}

/// A loot pile in the world (shared). See the module docs.
#[derive(Component, Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct LootPile {
    /// What players read (`Skeleton's loot`, `Chest`).
    pub title: String,
    /// How many items it holds.
    pub items: u32,
    /// The character that has it open.
    pub opened_by: Option<CharacterId>,
    /// How near a character's feet must be to open it (horizontal metres).
    pub reach: f32,
    /// What it looks like: a chest (a box) or a drop (a small bag).
    pub look: LootLook,
}

impl NetState for LootPile {
    const ID: &'static str = "gameplay.loot_pile";
}

/// How a pile is drawn.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum LootLook {
    Chest,
    Drop,
    /// A dead character's body (crawler phase 4).
    Corpse,
}

/// The items of a pile, on the authoritative machine only (see the module docs). Items that were
/// never stored have uid 0; they get one when they first enter a container.
#[derive(Component, Debug, Clone, Default, PartialEq)]
pub struct LootPileContents(pub Vec<GridItem>);

/// On a pile whose items are kept in a record (a corpse), on the authoritative machine only: the
/// record (contract container format). A window on it saves to that record, so taking an item is
/// one atomic write of the record and the looter's bag; the module that made the pile writes the
/// record first and removes it with the pile.
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub struct LootPileRecord(pub retreat_engine_api::RecordKey);

/// A player opened a pile (written by `world_loot` where the game is decided).
#[derive(Message, Debug, Clone, Copy, PartialEq, Eq)]
pub struct LootPileOpened {
    pub pile: Entity,
    /// The opener's body.
    pub body: Entity,
}

/// The entity name of the pile `name`: `loot_<name>`.
pub fn loot_pile_entity_name(name: &str) -> String {
    format!("loot_{name}")
}

/// Spawns a pile `loot_<name>` at `position` (feet height) holding `items`. Authoritative machine.
pub fn spawn_loot_pile(
    world: &mut World,
    name: &str,
    title: &str,
    look: LootLook,
    reach: f32,
    position: Vec3,
    items: Vec<GridItem>,
) -> Entity {
    world
        .spawn((
            Name::new(loot_pile_entity_name(name)),
            LootPile {
                title: title.to_string(),
                items: items.len() as u32,
                opened_by: None,
                reach,
                look,
            },
            NetPose::at(position),
            LootPileContents(items),
        ))
        .id()
}

/// Replaces a pile's items (and its shared count). Authoritative machine.
pub fn set_loot_pile_contents(world: &mut World, pile: Entity, items: Vec<GridItem>) {
    let count = items.len() as u32;
    world.entity_mut(pile).insert(LootPileContents(items));
    if let Some(mut shown) = world.get_mut::<LootPile>(pile)
        && shown.items != count
    {
        shown.items = count;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{ItemBase, ItemRarity};

    struct Counting(u64);
    impl Dice for Counting {
        fn below(&mut self, n: u64) -> u64 {
            self.0 += 1;
            self.0 % n
        }
    }

    fn catalog() -> GridItemCatalog {
        GridItemCatalog {
            bases: vec![
                ItemBase {
                    id: "sword".to_string(),
                    name: "Sword".to_string(),
                    size: UVec2::new(1, 3),
                    max_stack: 1,
                    rollable: true,
                    ..Default::default()
                },
                ItemBase {
                    id: "gold".to_string(),
                    name: "Gold".to_string(),
                    size: UVec2::ONE,
                    max_stack: 100,
                    ..Default::default()
                },
            ],
            rarities: vec![ItemRarity {
                id: "common".to_string(),
                name: "Common".to_string(),
                weight: 1,
                affixes: (0, 0),
                color: [1.0; 3],
            }],
            affixes: Vec::new(),
        }
    }

    #[test]
    fn a_table_rolls_its_items_and_gold_in_stacks() {
        let tables = LootTables {
            tables: vec![LootTable {
                id: "rats".to_string(),
                items: (2, 2),
                gold: (250, 250),
                bases: Vec::new(),
            }],
            gold_base: "gold".to_string(),
        };
        assert!(tables.problems(&catalog()).is_empty());
        let items = roll_loot(&catalog(), &tables, &tables.tables[0], 3, &mut Counting(0));
        let swords: Vec<&GridItem> = items.iter().filter(|item| item.base == "sword").collect();
        let gold: Vec<u32> = items
            .iter()
            .filter(|item| item.base == "gold")
            .map(|item| item.quantity)
            .collect();
        assert_eq!(swords.len(), 2);
        assert_eq!(swords[0].level_requirement, 3);
        assert_eq!(gold, [100, 100, 50]);
    }

    #[test]
    fn table_problems_name_unknown_bases() {
        let tables = LootTables {
            tables: vec![LootTable {
                id: "bad".to_string(),
                items: (1, 0),
                gold: (0, 0),
                bases: vec!["axe".to_string()],
            }],
            gold_base: "gold".to_string(),
        };
        let problems = tables.problems(&catalog()).join("\n");
        assert!(problems.contains("unknown item base `axe`"), "{problems}");
        assert!(problems.contains("minimum above its maximum"), "{problems}");
    }
}
