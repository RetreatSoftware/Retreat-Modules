//! The disconnect linger (crawler plan phase 4; decided with the user: a body whose player
//! disconnects in a dungeon stays in the world for a while, vulnerable).
//!
//! - A saved character's body that **stops being played outside a safe area** (its player
//!   disconnects, or logs out) is not removed: it gets the contract's `Lingering` for
//!   [`crate::PlayerSpawnConfig::linger_seconds`] and a player id no client has
//!   ([`lingering_player_id`]), so its player may play another character meanwhile and no command
//!   of anyone moves it. Its place is saved (a server crash during the linger keeps it where it was).
//!   In a safe area (the city) it leaves at once, as before.
//! - **Logging in during the linger takes the body back**: when the character is played again
//!   (`CharacterEntered`), the lingering body becomes the player's again where it stands.
//! - **The linger ends with the body alive** (decided with the user 2026-11-28): a safe extraction.
//!   Its place is saved as the city's arrival point and the body leaves; everything it carries
//!   stays its own, so the next login is in the city with all of it.
//! - **Killed during the linger:** the normal death rules (a corpse, death return to the city);
//!   a lingering body that is in a safe area leaves at once, saved there.

use bevy::prelude::*;
use retreat_engine_api::{RemovePhysicsBody, RetiredEntity};
use retreat_gameplay_api::{
    InArea, Lingering, MapAreas, PlayerId, PlayingCharacter, city_arrival, ticks_from_seconds,
};

use crate::PlayerSpawnConfig;
use crate::characters::{save_place, save_place_at};

/// Lingering bodies get player ids from here up: no client id reaches them.
pub const LINGERING_PLAYER_BASE: u32 = 0x8000_0000;

/// The player id a lingering body gets: one no client has (pure).
pub fn lingering_player_id(entry: u64) -> PlayerId {
    PlayerId(LINGERING_PLAYER_BASE | (entry as u32 & !LINGERING_PLAYER_BASE))
}

/// Whether a body in `area` must linger when its player stops playing: outside every safe area
/// (a map without areas never lingers). Pure.
pub fn lingers_in(areas: &MapAreas, area: Option<&InArea>) -> bool {
    if areas.0.is_empty() {
        return false;
    }
    area.and_then(|area| areas.get(&area.0.0))
        .is_some_and(|area| !area.rules.safe)
}

/// How many bodies started lingering on this machine (numbers their player ids).
#[derive(Resource, Debug, Default)]
pub(crate) struct LingerCount(u64);

/// A body whose player stopped playing: lingers outside a safe area, else is saved and removed.
pub(crate) fn leave_or_linger(world: &mut World, body: Entity) {
    let seconds = world.resource::<PlayerSpawnConfig>().linger_seconds;
    let lingers =
        seconds > 0.0 && lingers_in(world.resource::<MapAreas>(), world.get::<InArea>(body));
    save_place(world, body);
    if !lingers {
        world.entity_mut(body).insert(RemovePhysicsBody);
        return;
    }
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let entry = {
        let mut count = world.get_resource_or_insert_with(LingerCount::default);
        count.0 += 1;
        count.0
    };
    world.entity_mut(body).insert((
        Lingering {
            ticks_left: ticks_from_seconds(seconds, timestep).max(1),
        },
        lingering_player_id(entry),
    ));
}

/// The lingering body of `character`, if there is one.
pub(crate) fn lingering_body(
    world: &mut World,
    character: &retreat_gameplay_api::CharacterId,
) -> Option<Entity> {
    world
        .query_filtered::<(Entity, &PlayingCharacter), (
            With<Lingering>,
            Without<RetiredEntity>,
            Without<RemovePhysicsBody>,
        )>()
        .iter(world)
        .find(|(_, playing)| playing.id == *character)
        .map(|(entity, _)| entity)
}

/// Gives a lingering body back to `player` (logging in during the linger).
pub(crate) fn take_back(world: &mut World, body: Entity, player: PlayerId) {
    world.entity_mut(body).insert(player).remove::<Lingering>();
}

/// Every tick where the game is decided: lingering bodies count down; in a safe area (sent home by
/// death) a body leaves at once; at the end a living body is a safe extraction (saved at the city's
/// arrival point) and leaves.
pub(crate) fn count_down_lingering(world: &mut World) {
    let mut query = world.query_filtered::<(Entity, &Lingering, &Name), (
        Without<RetiredEntity>,
        Without<RemovePhysicsBody>,
    )>();
    let mut bodies: Vec<(String, Entity, Lingering)> = query
        .iter(world)
        .map(|(entity, lingering, name)| (name.to_string(), entity, *lingering))
        .collect();
    bodies.sort_by(|a, b| a.0.cmp(&b.0));
    for (_, body, lingering) in bodies {
        let still_dangerous = lingers_in(world.resource::<MapAreas>(), world.get::<InArea>(body));
        if !still_dangerous {
            save_place(world, body);
            world
                .entity_mut(body)
                .insert(RemovePhysicsBody)
                .remove::<Lingering>();
            continue;
        }
        if lingering.ticks_left > 1 {
            world.entity_mut(body).insert(Lingering {
                ticks_left: lingering.ticks_left - 1,
            });
            continue;
        }
        // Survived the linger: a safe extraction.
        match city_arrival(world, Some(body)) {
            Some(place) => save_place_at(world, body, place),
            None => save_place(world, body),
        }
        world
            .entity_mut(body)
            .insert(RemovePhysicsBody)
            .remove::<Lingering>();
    }
}

/// `assert.lingering <body> <yes|no>`: whether that body lingers (`no` also when it is gone).
pub(crate) fn assert_lingering_command(
    world: &mut World,
    args: &retreat_engine_api::CommandArgs,
) -> retreat_engine_api::CommandResult {
    args.expect_count(2)?;
    let name: String = args.parse(0, "body")?;
    let wanted: String = args.parse(1, "yes or no")?;
    let wanted = match wanted.as_str() {
        "yes" => true,
        "no" => false,
        other => return Err(args.failure(format!("say yes or no, not `{other}`"))),
    };
    let lingering = retreat_gameplay_api::named_entity(world, &name)
        .filter(|body| world.get::<RemovePhysicsBody>(*body).is_none())
        .is_some_and(|body| world.get::<Lingering>(body).is_some());
    if lingering == wanted {
        Ok(retreat_engine_api::CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "`{name}` {} lingering",
            if lingering { "is" } else { "is not" }
        )))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use retreat_gameplay_api::{Area, AreaId, AreaRules};

    #[test]
    fn only_bodies_outside_safe_areas_linger_and_their_ids_reach_no_client() {
        let area = |id: &str, safe: bool| Area {
            id: AreaId(id.to_string()),
            name: id.to_string(),
            rules: AreaRules {
                safe,
                pvp: !safe,
                tier: 0,
                max_entry_level: None,
            },
            min: Vec2::ZERO,
            max: Vec2::ONE,
            home: safe,
        };
        let areas = MapAreas(vec![area("city", true), area("dungeon", false)]);
        let in_area = |id: &str| InArea(AreaId(id.to_string()));
        assert!(lingers_in(&areas, Some(&in_area("dungeon"))));
        assert!(!lingers_in(&areas, Some(&in_area("city"))));
        assert!(!lingers_in(&areas, None));
        assert!(!lingers_in(&MapAreas::default(), Some(&in_area("dungeon"))));
        assert!(lingering_player_id(1).0 >= LINGERING_PLAYER_BASE);
        assert_ne!(lingering_player_id(1), lingering_player_id(2));
    }
}
