//! Keeping an open pile's contents equal to its window, and closing it.

use bevy::prelude::*;
use retreat_engine_api::{NetPose, RemoveNetEntity, RetiredEntity};
use retreat_gameplay_api::{
    CharacterSize, ContainerId, ContainerKind, Health, ItemContainer, LootPile, body_of_character,
    container_entity, container_items, is_authority, named_entity, remove_container,
    set_loot_pile_contents,
};

use crate::WorldLootConfig;

/// On an open loot container (server only): the name of the pile it shows.
#[derive(Component, Debug, Clone, PartialEq)]
pub(crate) struct OpenLootPile(pub String);

/// Closes loot container `id`: its items stay in the pile, the window goes, the pile is free.
pub(crate) fn close_loot(world: &mut World, id: &ContainerId) {
    let Some(entity) = container_entity(world, id) else {
        return;
    };
    let pile_name = world.get::<OpenLootPile>(entity).map(|open| open.0.clone());
    let pile = pile_name.and_then(|name| named_entity(world, &name));
    if let Some(pile) = pile {
        copy_into_pile(world, id, pile);
        if let Some(mut shown) = world.get_mut::<LootPile>(pile) {
            shown.opened_by = None;
        }
    }
    remove_container(world, id);
}

fn copy_into_pile(world: &mut World, id: &ContainerId, pile: Entity) {
    let mut placed = container_items(world, id);
    placed.sort_by_key(|placed| (placed.place.y, placed.place.x, placed.item.uid));
    let items = placed.into_iter().map(|placed| placed.item).collect();
    let same = world
        .get::<retreat_gameplay_api::LootPileContents>(pile)
        .is_some_and(|contents| contents.0 == items);
    if !same {
        set_loot_pile_contents(world, pile, items);
    }
}

/// Every tick where the game is decided: open piles follow their windows; a window closes when its
/// character is far, dead or gone, or its pile is gone; a pile marked open without a window is free.
pub(crate) fn follow_open_piles(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let factor = world.resource::<WorldLootConfig>().close_reach_factor;
    let size = *world.resource::<CharacterSize>();
    let mut query = world.query_filtered::<(&ItemContainer, &OpenLootPile), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let open: Vec<(ItemContainer, String)> = query
        .iter(world)
        .filter(|(container, _)| container.kind == ContainerKind::Loot)
        .map(|(container, open)| (container.clone(), open.0.clone()))
        .collect();
    let mut still_open = Vec::new();
    for (container, pile_name) in open {
        let pile = named_entity(world, &pile_name);
        let body = body_of_character(world, &container.character).map(|(body, _)| body);
        let near = match (pile, body) {
            (Some(pile), Some(body)) => {
                let reach = world.get::<LootPile>(pile).map_or(0.0, |shown| shown.reach);
                let at = world
                    .get::<NetPose>(pile)
                    .map_or(Vec3::ZERO, |pose| pose.translation);
                let feet = world
                    .get::<Transform>(body)
                    .map_or(Vec3::MAX, |transform| size.feet(transform.translation));
                let alive = world.get::<Health>(body).is_none_or(Health::is_alive);
                alive && at.xz().distance(feet.xz()) <= reach * factor
            }
            _ => false,
        };
        if near {
            copy_into_pile(world, &container.id, pile.expect("checked"));
            still_open.push(pile_name);
        } else {
            close_loot(world, &container.id);
        }
    }
    let mut piles = world.query_filtered::<(&Name, &mut LootPile), Without<RetiredEntity>>();
    for (name, mut shown) in piles.iter_mut(world) {
        if shown.opened_by.is_some() && !still_open.contains(&name.to_string()) {
            shown.opened_by = None;
        }
    }
}
