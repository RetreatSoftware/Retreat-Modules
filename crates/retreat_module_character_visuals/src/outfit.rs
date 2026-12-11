//! What a character wears, drawn on its model (2026-12-08): the contract's `ShownEquipment` (the
//! base of every equipped item, public) turned into the engine's `CharacterOutfit` through the
//! game's item looks ([`ItemLook`]). Render only, derived on every machine from shared state.

use bevy::prelude::*;
use retreat_engine_api::{AttachmentMount, CharacterOutfit, RetiredEntity, VisualAttachment};
use retreat_gameplay_api::{PlayerId, SeenFromEyes, ShownEquipment};

use crate::config::{CharacterVisualsConfig, EyeViewHides};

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

/// `outfit` as seen from the wearer's own eyes: the eye view's parts hidden too, and nothing worn
/// on its joints (a helmet) drawn.
pub fn eye_view_outfit(outfit: CharacterOutfit, hides: &EyeViewHides) -> CharacterOutfit {
    let mut seen = outfit;
    seen.attachments.retain(|attachment| {
        !matches!(&attachment.mount, AttachmentMount::Joint(joint) if hides.joints.contains(joint))
    });
    for part in &hides.parts {
        if !seen.hidden_parts.contains(part) {
            seen.hidden_parts.push(part.clone());
        }
    }
    seen
}

type Wearers<'w, 's> = Query<
    'w,
    's,
    (
        Entity,
        Option<&'static ShownEquipment>,
        Option<&'static CharacterOutfit>,
        Has<SeenFromEyes>,
    ),
    (With<PlayerId>, Without<RetiredEntity>),
>;

/// Keeps every player's `CharacterOutfit` equal to what it wears (only when it differs), as seen
/// from its own eyes while it has `SeenFromEyes`.
pub(crate) fn dress_outfits(
    players: Wearers,
    config: Res<CharacterVisualsConfig>,
    mut commands: Commands,
) {
    if config.item_looks.is_empty() && config.eye_view.is_empty() {
        return;
    }
    for (entity, worn, outfit, seen_from_eyes) in &players {
        let mut wanted = worn.map_or_else(CharacterOutfit::default, |worn| {
            outfit_for(worn, &config.item_looks)
        });
        if seen_from_eyes {
            wanted = eye_view_outfit(wanted, &config.eye_view);
        }
        if outfit != Some(&wanted) {
            commands.entity(entity).insert(wanted);
        }
    }
}
