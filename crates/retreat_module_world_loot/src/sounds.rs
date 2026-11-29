//! An item taken from a pile, heard by the player who took it, the same everywhere (`None`: a UI
//! sound; crawler phase 6). Taking is another module's move (`bag.put`, `equipment.put`), so this
//! module hears it from the synced, private item state: an item that was in this machine's
//! player's loot window (`loot/<character>`) and is now in another container was taken. The id is
//! the item's uid (`loot/<uid>`, unique for good), so a replay never repeats it. An item that
//! leaves with the closing window (removed, not moved) is not a take.

use std::collections::BTreeSet;

use bevy::prelude::*;
use retreat_engine_api::{EffectTime, NetLocalClient, RemoveNetEntity, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{
    ContainerKind, GridItem, ItemPlace, ItemUid, SoloPlayer, container_id, local_player_id,
    playing_body,
};

use crate::WorldLootConfig;

/// Every tick on every machine: plays the take sound for each item that left this machine's
/// player's loot window for another container since the last tick.
pub(crate) fn play_take_sounds(world: &mut World, mut in_window: Local<BTreeSet<ItemUid>>) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let Some((_, playing)) = local.and_then(|player| playing_body(world, player)) else {
        in_window.clear();
        return;
    };
    let window = container_id(ContainerKind::Loot, &playing.id);
    let mut query = world.query_filtered::<(&GridItem, &ItemPlace), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut now = BTreeSet::new();
    let mut taken = Vec::new();
    for (item, place) in query.iter(world) {
        if place.container == window {
            now.insert(item.uid);
        } else if in_window.contains(&item.uid) {
            taken.push(item.uid);
        }
    }
    *in_window = now;
    let Some(cue) = world.resource::<WorldLootConfig>().take_sound.clone() else {
        return;
    };
    let mut sounds = world.resource_mut::<SoundEvents>();
    for uid in taken {
        let id = format!("loot/{}", uid.0);
        sounds.play(cue.event(id, None, EffectTime::Present));
    }
}
