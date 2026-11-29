//! `portal.enter` and the assertions.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, NetLocalClient, RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    CharacterSize, DungeonEntrances, EntryPortalSpots, Health, MapAreas, MapMarker, MarkerKind,
    Protection, SoloPlayer, SpawnPoint, actor, character_level, local_player_id, playing_body,
    refused, route_request, send_character_to, ticks_from_seconds,
};

use crate::entrance::{WayOut, announce_arrival};
use crate::{EntryPortalsConfig, PortalNotice, may_enter};

/// Shows `text` to the player of `body`.
pub(crate) fn notice(world: &mut World, body: Entity, text: impl Into<String>) {
    let serial = world
        .get::<PortalNotice>(body)
        .map_or(0, |notice| notice.serial)
        + 1;
    world.entity_mut(body).insert(PortalNotice {
        text: text.into(),
        serial,
    });
}

/// `portal.enter`: a player request (see the module docs).
pub(crate) fn enter_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "portal.enter".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    if world
        .get::<Health>(body)
        .is_some_and(|health| !health.is_alive())
    {
        return Ok(CommandOutcome::Continue);
    }
    let center = world
        .get::<Transform>(body)
        .map_or(Vec3::MAX, |transform| transform.translation);
    let feet = world.resource::<CharacterSize>().feet(center);
    let Some(spot) = world.resource::<EntryPortalSpots>().near(feet).cloned() else {
        notice(world, body, "Stand in a portal to enter");
        return Ok(CommandOutcome::Continue);
    };
    let Some(area) = world.resource::<MapAreas>().get(&spot.dungeon.0).cloned() else {
        return Err(args.failure(format!(
            "portal `{}` leads to area `{}`, which the map does not have",
            spot.name, spot.dungeon.0
        )));
    };
    let level = character_level(world, body);
    if !may_enter(level, area.rules.max_entry_level) {
        let max = area.rules.max_entry_level.unwrap_or(0);
        notice(
            world,
            body,
            format!("Level {level} is too high (at most {max})"),
        );
        return Ok(CommandOutcome::Continue);
    }
    let entrances = world.resource::<DungeonEntrances>().clone();
    let Some(entrance) = entrances
        .of_area(world.resource::<MapAreas>(), &area.id)
        .cloned()
    else {
        return Err(args.failure(format!(
            "area `{}` has no entrance to arrive at; add one to the map's `dungeon_entrances`",
            area.id.0
        )));
    };
    send_character_to(
        world,
        body,
        SpawnPoint {
            feet: entrance.feet,
            yaw: entrance.yaw,
        },
    );
    let config = world.resource::<EntryPortalsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let protection = ticks_from_seconds(config.protection_seconds, timestep);
    if protection > 0 {
        world.entity_mut(body).insert(Protection {
            ticks_left: protection,
        });
    }
    let way_out = ticks_from_seconds(config.way_out_seconds, timestep);
    if way_out > 0 {
        world.entity_mut(body).insert(WayOut {
            ticks_left: way_out,
        });
    }
    if world
        .get::<PortalNotice>(body)
        .is_some_and(|notice| !notice.text.is_empty())
    {
        notice(world, body, "");
    }
    announce_arrival(world, &entrance);
    crate::sounds::count_trip(world, body, entrance.feet);
    Ok(CommandOutcome::Continue)
}

fn named_entity_arg(
    world: &mut World,
    args: &CommandArgs,
) -> Result<Entity, retreat_engine_api::CommandError> {
    let name: String = args.parse(0, "entity")?;
    retreat_gameplay_api::named_entity(world, &name)
        .ok_or_else(|| args.failure(format!("there is no entity `{name}`")))
}

/// `assert.protected <entity>`.
pub(crate) fn assert_protected(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let entity = named_entity_arg(world, args)?;
    if world.get::<Protection>(entity).is_some() {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure("it is not protected"))
    }
}

/// `assert.unprotected <entity>`.
pub(crate) fn assert_unprotected(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let entity = named_entity_arg(world, args)?;
    match world.get::<Protection>(entity) {
        None => Ok(CommandOutcome::Continue),
        Some(protection) => Err(args.failure(format!(
            "it is protected for {} more ticks",
            protection.ticks_left
        ))),
    }
}

/// `assert.entrance_portals <count>`: this machine sees exactly this many entrance portals.
pub(crate) fn assert_entrance_portals(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let mut markers =
        world.query_filtered::<&MapMarker, (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let found = markers
        .iter(world)
        .filter(|marker| marker.kind == MarkerKind::EntrancePortal)
        .count();
    if found == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{found} entrance portals are seen, expected {expected}"
        )))
    }
}

/// `assert.portal_notice <text...>`: this machine's player's portal notice (empty: none).
pub(crate) fn assert_notice(world: &mut World, args: &CommandArgs) -> CommandResult {
    let expected = args.rest(0).join(" ");
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )
    .ok_or_else(|| args.failure("this machine has no player"))?;
    let (body, _) = playing_body(world, player)
        .ok_or_else(|| args.failure("this machine's player is not playing"))?;
    let text = world
        .get::<PortalNotice>(body)
        .map_or(String::new(), |notice| notice.text.clone());
    if text == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the portal notice is `{text}`, expected `{expected}`"
        )))
    }
}

/// `assert.way_out <entity> <yes|no>`: whether that character may still leave through the entrance.
pub(crate) fn assert_way_out(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let entity = named_entity_arg(world, args)?;
    let wanted: String = args.parse(1, "yes or no")?;
    let open = world.get::<WayOut>(entity).is_some();
    match (wanted.as_str(), open) {
        ("yes", true) | ("no", false) => Ok(CommandOutcome::Continue),
        ("yes", false) => Err(args.failure("its way out is closed")),
        ("no", true) => Err(args.failure("its way out is still open")),
        (other, _) => Err(args.failure(format!("say yes or no, not `{other}`"))),
    }
}
