//! A purchase, heard by its buyer only, the same everywhere (`None`: a UI sound; crawler phase 6).
//! Buying is decided where the game is decided, so the buyer hears it from the synced, private
//! [`MarketPurchases`] on its market window (`market/<character>`, given at 0 when the window
//! opens, so the first sight is silent). Taking one's own listing back is not a purchase. The id is
//! the bought item's uid (`purchase/<uid>`, unique for good), so a replay or a reopened window never
//! repeats it.

use bevy::platform::collections::HashMap;
use bevy::prelude::*;
use retreat_engine_api::{EffectTime, NetLocalClient, NetState, RetiredEntity, SoundEvents};
use retreat_gameplay_api::{
    ContainerId, ItemContainer, ItemUid, SoloPlayer, container_entity, local_player_id,
    playing_body,
};
use serde::{Deserialize, Serialize};

use crate::MarketConfig;

/// On a market window (shared, private to its player): the purchases made through it and the uid
/// of the last item bought.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct MarketPurchases {
    pub count: u32,
    pub last_item: ItemUid,
}

impl NetState for MarketPurchases {
    const ID: &'static str = "market.purchases";
}

/// Counts a purchase of `item` through market window `window` (where the game is decided).
pub(crate) fn count_purchase(world: &mut World, window: &ContainerId, item: ItemUid) {
    let Some(entity) = container_entity(world, window) else {
        return;
    };
    let count = world
        .get::<MarketPurchases>(entity)
        .map_or(0, |purchases| purchases.count);
    world.entity_mut(entity).insert(MarketPurchases {
        count: count + 1,
        last_item: item,
    });
}

/// Every tick on every machine: plays when this machine's player's market window counts more
/// purchases than this machine saw. The first sight of a window is silent.
pub(crate) fn play_purchase_sounds(world: &mut World, mut heard: Local<HashMap<Entity, u32>>) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let Some((_, playing)) = local.and_then(|player| playing_body(world, player)) else {
        return;
    };
    let mut windows = world
        .query_filtered::<(Entity, &ItemContainer, &MarketPurchases), Without<RetiredEntity>>();
    let own: Vec<(Entity, MarketPurchases)> = windows
        .iter(world)
        .filter(|(_, container, _)| container.character == playing.id)
        .map(|(entity, _, purchases)| (entity, *purchases))
        .collect();
    for (entity, purchases) in own {
        let Some(before) = heard.get(&entity).copied() else {
            heard.insert(entity, purchases.count);
            continue;
        };
        if purchases.count <= before {
            continue;
        }
        heard.insert(entity, purchases.count);
        if let Some(cue) = world.resource::<MarketConfig>().purchase_sound.clone() {
            let id = format!("purchase/{}", purchases.last_item.0);
            let event = cue.event(id, None, EffectTime::Present);
            world.resource_mut::<SoundEvents>().play(event);
        }
    }
}
