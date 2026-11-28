//! Death return (crawler plan phase 4; decided with the user 2026-11-27): the dead go **back to the
//! city at once, carrying nothing**; the corpse stays in the dungeon (`corpse_loot`'s). Level,
//! class, stats and abilities survive death (nothing here touches them).
//!
//! On the contract's `CombatantDied` of a body that plays a saved character (in
//! `GameplaySystems::Rewards`, where the game is decided): the body is sent to the home area's
//! arrival point (`city_arrival`: the spawn point farthest from other characters) with
//! `send_character_to`, and the contract's `ReviveRequested` asks the health module to bring it
//! back with full health (in `GameplaySystems::Respawned`). Taking what it carried is the corpse
//! module's, in the same tick; without that module the character keeps its things.

use bevy::ecs::message::MessageCursor;
use bevy::prelude::*;
use retreat_gameplay_api::{
    CombatFaction, CombatantDied, GameplaySystems, PlayingCharacter, ReviveRequested,
    add_gameplay_contract, city_arrival, is_authority, send_character_to,
};

/// Adds death return.
pub struct DeathReturnModulePlugin;

impl Plugin for DeathReturnModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.add_systems(
            FixedUpdate,
            return_the_dead.in_set(GameplaySystems::Rewards),
        );
    }
}

/// Sends every player who died this tick home and asks for its revival.
fn return_the_dead(world: &mut World, mut cursor: Local<MessageCursor<CombatantDied>>) {
    let died: Vec<CombatantDied> = cursor
        .read(world.resource::<Messages<CombatantDied>>())
        .copied()
        .collect();
    if !is_authority(world) {
        return;
    }
    for death in died {
        if death.faction != CombatFaction::Player
            || world.get::<PlayingCharacter>(death.victim).is_none()
        {
            continue;
        }
        let Some(place) = city_arrival(world, Some(death.victim)) else {
            error!("death_return: the map has no home area spawn point to return to");
            continue;
        };
        send_character_to(world, death.victim, place);
        world.write_message(ReviveRequested {
            target: death.victim,
        });
    }
}
