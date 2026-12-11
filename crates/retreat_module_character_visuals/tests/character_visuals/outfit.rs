//! Worn items as an outfit, and as seen from the wearer's own eyes (the pure `outfit_for` and
//! `eye_view_outfit`; moved here from `src/outfit.rs`, where `[lib] test = false` never ran them).

use super::*;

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

#[test]
fn seen_from_the_eyes_the_head_and_a_helmet_are_not_drawn() {
    let looks = vec![
        look("sword", AttachmentMount::Joint("socket_hand_r".into()), &[]),
        look("cap", AttachmentMount::Joint("socket_head".into()), &[]),
        look("shirt", AttachmentMount::Skinned, &["body_torso"]),
    ];
    let worn = ShownEquipment {
        worn: vec![
            (EquipSlot::Head, "cap".to_string()),
            (EquipSlot::Chest, "shirt".to_string()),
            (EquipSlot::MainHand, "sword".to_string()),
        ],
    };
    let hides = EyeViewHides {
        parts: vec!["body_head".to_string()],
        joints: vec!["socket_head".to_string()],
    };
    let seen = eye_view_outfit(outfit_for(&worn, &looks), &hides);
    let models: Vec<&str> = seen.attachments.iter().map(|a| a.model.as_str()).collect();
    assert_eq!(models, ["items/shirt.glb", "items/sword.glb"]);
    assert_eq!(seen.hidden_parts, ["body_torso", "body_head"]);
    assert_eq!(
        eye_view_outfit(CharacterOutfit::default(), &EyeViewHides::default()),
        CharacterOutfit::default()
    );
}
