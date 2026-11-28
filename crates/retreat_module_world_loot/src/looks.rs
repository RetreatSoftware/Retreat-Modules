//! How piles look (chests, drops, corpses) and when the "Loot" panel shows. Render only.

use bevy::prelude::*;
use retreat_engine_api::{BoxVisual, NetLocalClient, UiPanels, VisualMotion};
use retreat_gameplay_api::{
    ContainerKind, LootLook, LootPile, SoloPlayer, container_entity, container_id, local_player_id,
    playing_body,
};

use crate::PANEL;
use crate::commands::pile_in_reach;

/// A chest: a box, lighter while it holds something. A drop: a small glowing box that turns.
pub(crate) fn dress_piles(piles: Query<(Entity, Ref<LootPile>)>, mut commands: Commands) {
    for (entity, pile) in &piles {
        if !pile.is_changed() {
            continue;
        }
        let full = pile.items > 0;
        let look = match pile.look {
            LootLook::Chest => BoxVisual {
                size: Vec3::new(1.2, 0.8, 0.8),
                color: if full {
                    Color::srgb(0.75, 0.5, 0.2)
                } else {
                    Color::srgb(0.3, 0.22, 0.15)
                },
                glow: if full { 0.4 } else { 0.0 },
            },
            LootLook::Drop => BoxVisual {
                size: Vec3::splat(0.4),
                color: Color::srgb(1.0, 0.8, 0.2),
                glow: 1.2,
            },
            // A body lying on the floor, a little lighter while something is left on it.
            LootLook::Corpse => BoxVisual {
                size: Vec3::new(1.3, 0.35, 0.6),
                color: if full {
                    Color::srgb(0.55, 0.18, 0.16)
                } else {
                    Color::srgb(0.28, 0.12, 0.11)
                },
                glow: if full { 0.25 } else { 0.0 },
            },
        };
        commands.entity(entity).insert(look);
        if pile.look == LootLook::Drop && pile.is_added() {
            commands.entity(entity).insert(VisualMotion {
                turn: 1.5,
                bob_height: 0.1,
                bob_seconds: 1.5,
            });
        }
    }
}

/// The panel shows while this machine's character stands at a pile or has one open.
pub(crate) fn show_panel(world: &mut World) {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let wanted = player
        .and_then(|player| playing_body(world, player))
        .is_some_and(|(body, playing)| {
            let open = container_id(ContainerKind::Loot, &playing.id);
            container_entity(world, &open).is_some() || pile_in_reach(world, body).is_some()
        });
    if world.resource::<UiPanels>().is_visible(PANEL) != wanted {
        world
            .resource_mut::<UiPanels>()
            .set_visible(PANEL, wanted)
            .expect("registered");
    }
}
