//! `portal.*`, the entrance portals' life and the assertions.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, NetLocalClient, NetPose, NetZoneWide,
    RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    Announcement, CharacterSize, EntryPortalSpots, Health, MapAreas, MapMarker, MarkerKind,
    Protection, SoloPlayer, actor, character_level, is_authority, local_player_id, playing_body,
    random_arrival, refused, route_request, send_character_to, ticks_from_seconds,
};

use crate::{EntrancePortal, EntryPortalsConfig, PortalNotice, may_enter};

/// Shows `text` to the player of `body`.
fn notice(world: &mut World, body: Entity, text: impl Into<String>) {
    let serial = world
        .get::<PortalNotice>(body)
        .map_or(0, |notice| notice.serial)
        + 1;
    world.entity_mut(body).insert(PortalNotice {
        text: text.into(),
        serial,
    });
}

/// How many entrance portals were opened on this machine (numbers their names).
#[derive(Resource, Debug, Default)]
struct EntranceCount(u64);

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
    let Some(place) = random_arrival(world, &area.id) else {
        return Err(args.failure(format!(
            "area `{}` has no spawn point to arrive at; add one to the map",
            area.id.0
        )));
    };
    send_character_to(world, body, place);
    let config = world.resource::<EntryPortalsConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let protection = ticks_from_seconds(config.protection_seconds, timestep);
    if protection > 0 {
        world.entity_mut(body).insert(Protection {
            ticks_left: protection,
        });
    }
    if world
        .get::<PortalNotice>(body)
        .is_some_and(|notice| !notice.text.is_empty())
    {
        notice(world, body, "");
    }
    let lifetime = ticks_from_seconds(config.entrance_seconds, timestep);
    if lifetime > 0 {
        let number = {
            let mut count = world.get_resource_or_insert_with(EntranceCount::default);
            count.0 += 1;
            count.0
        };
        world.spawn((
            Name::new(format!("entrance_{number}")),
            NetPose::at(place.feet),
            Transform::from_translation(place.feet),
            NetZoneWide,
            MapMarker {
                kind: MarkerKind::EntrancePortal,
            },
            Announcement {
                text: "Someone arrived: a portal opened".to_string(),
                ticks_left: lifetime,
            },
            EntrancePortal {
                ticks_left: lifetime,
            },
        ));
    }
    Ok(CommandOutcome::Continue)
}

/// Where the game is decided: entrance portals and their announcements count down and go.
pub(crate) fn age_entrance_portals(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let mut query = world.query_filtered::<(Entity, &EntrancePortal, Option<&Announcement>), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let portals: Vec<(Entity, EntrancePortal, Option<Announcement>)> = query
        .iter(world)
        .map(|(entity, portal, announcement)| (entity, *portal, announcement.cloned()))
        .collect();
    for (entity, portal, announcement) in portals {
        if portal.ticks_left <= 1 {
            world.entity_mut(entity).insert(RemoveNetEntity);
            continue;
        }
        let ticks_left = portal.ticks_left - 1;
        world
            .entity_mut(entity)
            .insert(EntrancePortal { ticks_left });
        if let Some(mut announcement) = announcement {
            announcement.ticks_left = ticks_left;
            world.entity_mut(entity).insert(announcement);
        }
    }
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
