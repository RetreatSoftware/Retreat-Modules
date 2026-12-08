//! What a character visibly wears, so every machine can draw its equipment (equipment shown on
//! the character, 2026-12-08). Items are private to their owner (`NetPrivateTo`); this is their
//! small public projection: only the base of each equipped item, never its rolls.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

use crate::EquipSlot;

/// On a playing character (shared, replicated to everyone who sees it, sent only when it
/// changes). One writer: `equipment` (where the game is decided), from the character's equipment
/// container. Readers: the character's looks (`character_visuals`).
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct ShownEquipment {
    /// `(slot, item base id)` of every filled slot, in `EquipSlot::ALL` order.
    pub worn: Vec<(EquipSlot, String)>,
}

impl NetState for ShownEquipment {
    const ID: &'static str = "gameplay.shown_equipment";
}

impl ShownEquipment {
    /// The base worn in `slot`, if any.
    pub fn base_in(&self, slot: EquipSlot) -> Option<&str> {
        self.worn
            .iter()
            .find(|(worn_slot, _)| *worn_slot == slot)
            .map(|(_, base)| base.as_str())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_base_of_a_slot_is_found_and_an_empty_slot_has_none() {
        let shown = ShownEquipment {
            worn: vec![
                (EquipSlot::Chest, "chain_shirt".to_string()),
                (EquipSlot::MainHand, "short_sword".to_string()),
            ],
        };
        assert_eq!(shown.base_in(EquipSlot::MainHand), Some("short_sword"));
        assert_eq!(shown.base_in(EquipSlot::Head), None);
    }
}
