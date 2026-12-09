//! Who acts and who may be hurt.

use bevy::prelude::*;
use retreat_engine_api::{NetLocalClient, RemoveNetEntity, RetiredEntity};
use retreat_gameplay_api::{
    AreaRules, CharacterStats, CombatFaction, Health, HitStun, MapAreas, PlayerId, SoloPlayer,
    is_stunned, local_player_id,
};

/// This machine's player's body, if it has one (`None` on a server).
pub fn local_body(world: &mut World) -> Option<Entity> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    retreat_gameplay_api::character_of(world, player).filter(|body| {
        world.get::<PlayerId>(*body).is_some() && world.get::<RemoveNetEntity>(*body).is_none()
    })
}

/// Alive: has hit points left (a combatant without `Health` counts as alive).
pub fn is_alive(world: &World, entity: Entity) -> bool {
    world.get::<Health>(entity).is_none_or(Health::is_alive)
}

/// Whether `entity` is reeling from a hit (the contract's `HitStun`): it may start nothing.
pub fn is_hit_stunned(world: &World, entity: Entity) -> bool {
    is_stunned(world.get::<HitStun>(entity))
}

/// Every live combatant without hit points (what a cast should pass through).
pub fn dead_combatants(world: &mut World) -> Vec<Entity> {
    let mut query = world.query_filtered::<(Entity, &Health), Without<RetiredEntity>>();
    query
        .iter(world)
        .filter(|(_, health)| !health.is_alive())
        .map(|(entity, _)| entity)
        .collect()
}

/// The rules of the area at `position`, if the map has areas there.
pub fn area_rules_at(world: &World, position: Vec3) -> Option<AreaRules> {
    world
        .get_resource::<MapAreas>()
        .and_then(|areas| areas.at(position))
        .map(|area| area.rules)
}

/// Whether `attacker` may hurt `target` now: the target is a living combatant (it has a
/// `CombatFaction`), is not the attacker, and the contract's `can_harm` allows it in the target's
/// area (party members never hurt each other).
pub fn may_harm(world: &World, attacker: Option<Entity>, target: Entity) -> bool {
    if attacker == Some(target) || !is_alive(world, target) {
        return false;
    }
    // Arrival protection (crawler phase 4): a protected character is not hurt.
    if world
        .get::<retreat_gameplay_api::Protection>(target)
        .is_some()
    {
        return false;
    }
    let Some(target_faction) = world.get::<CombatFaction>(target).copied() else {
        return false;
    };
    let attacker_faction = attacker.and_then(|entity| world.get::<CombatFaction>(entity).copied());
    let position = world
        .get::<Transform>(target)
        .map_or(Vec3::ZERO, |transform| transform.translation);
    let parties = |entity: Option<Entity>| {
        entity.and_then(|entity| {
            world
                .get::<retreat_gameplay_api::PartyMember>(entity)
                .copied()
        })
    };
    retreat_gameplay_api::can_harm(
        attacker_faction,
        target_faction,
        area_rules_at(world, position).as_ref(),
        retreat_gameplay_api::same_party(parties(attacker), parties(Some(target))),
    )
}

/// The entity named `name` (not a removed one).
pub fn named(world: &mut World, name: &str) -> Option<Entity> {
    let mut query = world.query_filtered::<(Entity, &Name), Without<RetiredEntity>>();
    query
        .iter(world)
        .find(|(_, found)| found.as_str() == name)
        .map(|(entity, _)| entity)
}

/// A body's power in percent for melee, ranged or spells (100 without stats).
pub fn power_of(world: &World, body: Entity, pick: fn(&CharacterStats) -> u32) -> u32 {
    world.get::<CharacterStats>(body).map_or(100, pick)
}
