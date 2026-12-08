//! What a character wears, drawn on its model (2026-12-08): the contract's `ShownEquipment` (the
//! base of every equipped item, public) turned into the engine's `CharacterOutfit` through the
//! game's item looks ([`ItemLook`]). Render only, derived on every machine from shared state.

use bevy::prelude::*;
use retreat_engine_api::{AttachmentMount, CharacterOutfit, RetiredEntity, VisualAttachment};
use retreat_gameplay_api::{PlayerId, ShownEquipment};

use crate::config::CharacterVisualsConfig;

/// How one item base looks when worn: a model and the body parts it replaces. Game data.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ItemLook {
    /// The item base id (`short_sword`).
    pub base: String,
    /// A glTF path in the app's assets.
    pub model: String,
    /// On a socket joint (weapons, shields, helmets) or skinned to the character's skeleton
    /// (armor made on the same skeleton).
    pub mount: AttachmentMount,
    /// Nodes of the character model it replaces (`body_torso`), hidden while it is worn so the
    /// two never overlap.
    pub hides: Vec<String>,
}

/// The outfit for what is worn, in the order the slots are listed; a base without a look is not
/// drawn (the character stays as it is there). Parts hidden by two pieces are listed once.
pub fn outfit_for(worn: &ShownEquipment, looks: &[ItemLook]) -> CharacterOutfit {
    let mut outfit = CharacterOutfit::default();
    for (_, base) in &worn.worn {
        let Some(look) = looks.iter().find(|look| &look.base == base) else {
            continue;
        };
        outfit.attachments.push(VisualAttachment {
            model: look.model.clone(),
            mount: look.mount.clone(),
        });
        for part in &look.hides {
            if !outfit.hidden_parts.contains(part) {
                outfit.hidden_parts.push(part.clone());
            }
        }
    }
    outfit
}

type Wearers<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        Option<&'static ShownEquipment>,
        Option<&'static CharacterOutfit>,
    ),
    (With<PlayerId>, Without<RetiredEntity>),
>;

/// Keeps every player's `CharacterOutfit` equal to what it wears (only when it differs).
pub(crate) fn dress_outfits(
    players: Wearers,
    config: Res<CharacterVisualsConfig>,
    mut commands: Commands,
) {
    if config.item_looks.is_empty() {
        return;
    }
    for (entity, worn, outfit) in &players {
        let wanted = worn.map_or_else(CharacterOutfit::default, |worn| {
            outfit_for(worn, &config.item_looks)
        });
        if outfit != Some(&wanted) {
            commands.entity(entity).insert(wanted);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use retreat_gameplay_api::EquipSlot;

    fn look(base: &str, mount: AttachmentMount, hides: &[&str]) -> ItemLook {
        ItemLook {
            base: base.to_string(),
            model: format!("items/{base}.glb"),
            mount,
            hides: hides.iter().map(|part| part.to_string()).collect(),
        }
    }

    #[test]
    fn worn_items_become_attachments_and_hide_what_they_replace() {
        let looks = vec![
            look("sword", AttachmentMount::Joint("socket_hand_r".into()), &[]),
            look("shirt", AttachmentMount::Skinned, &["body_torso"]),
            look(
                "robe",
                AttachmentMount::Skinned,
                &["body_torso", "body_legs"],
            ),
        ];
        let worn = ShownEquipment {
            worn: vec![
                (EquipSlot::Chest, "robe".to_string()),
                (EquipSlot::Legs, "shirt".to_string()),
                (EquipSlot::MainHand, "sword".to_string()),
                (EquipSlot::OffHand, "no_look".to_string()),
            ],
        };
        let outfit = outfit_for(&worn, &looks);
        let models: Vec<&str> = outfit
            .attachments
            .iter()
            .map(|a| a.model.as_str())
            .collect();
        assert_eq!(
            models,
            ["items/robe.glb", "items/shirt.glb", "items/sword.glb"]
        );
        assert_eq!(outfit.hidden_parts, ["body_torso", "body_legs"]);
        assert_eq!(
            outfit_for(&ShownEquipment::default(), &looks),
            CharacterOutfit::default()
        );
    }
}
