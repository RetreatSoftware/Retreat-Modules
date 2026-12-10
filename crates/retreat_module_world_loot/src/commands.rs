//! `loot.*` and the assertions.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandOutcome, CommandResult, NetLocalClient, NetPose, RemoveNetEntity,
    RetiredEntity,
};
use retreat_gameplay_api::{
    CharacterSize, ContainerKind, ContainerLayout, GridItem, Health, ItemContainer, ItemPlace,
    ItemTransaction, LootPile, LootPileContents, LootPileOpened, LootPileRecord, PlacedItem,
    PlayerId, PlayingCharacter, SoloPlayer, actor, allocate_item_uids, apply_item_transaction,
    arrange_items, character_record_owner, container_entity, container_id, local_player_id,
    loot_pile_entity_name, playing_body, put_request, read_container, refused, remove_container,
    route_request, show_item_notice, spawn_container,
};

use crate::channel;
use crate::sync::{OpenLootPile, close_loot};
use crate::{LOOT_RECORD_PART, WorldLootConfig};

/// The most rows a loot window grows to.
const MAX_ROWS: u32 = 40;

/// The nearest pile whose reach covers `body`'s feet (ties by name).
pub(crate) fn pile_in_reach(world: &mut World, body: Entity) -> Option<Entity> {
    let center = world.get::<Transform>(body)?.translation;
    let feet = world.resource::<CharacterSize>().feet(center);
    let mut piles = world.query_filtered::<(Entity, &Name, &LootPile, &NetPose), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut near: Vec<(f32, String, Entity)> = piles
        .iter(world)
        .filter_map(|(entity, name, pile, pose)| {
            let distance = pose.translation.xz().distance(feet.xz());
            (distance <= pile.reach).then(|| (distance, name.to_string(), entity))
        })
        .collect();
    near.sort_by(|a, b| a.0.total_cmp(&b.0).then_with(|| a.1.cmp(&b.1)));
    near.first().map(|(_, _, entity)| *entity)
}

/// Places `items` in a grid of `columns`: the rows they need (at least `min_rows`).
fn arrange(items: &[GridItem], columns: u32, min_rows: u32) -> (u32, Vec<(GridItem, UVec2, bool)>) {
    arrange_items(items, columns, min_rows, MAX_ROWS)
}

/// `loot.open`: a player request (see the module docs).
pub(crate) fn open_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "loot.open".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, playing)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    let id = container_id(ContainerKind::Loot, &playing.id);
    if container_entity(world, &id).is_some() {
        return Ok(CommandOutcome::Continue);
    }
    if world
        .get::<Health>(body)
        .is_some_and(|health| !health.is_alive())
    {
        return Ok(CommandOutcome::Continue);
    }
    let Some(pile) = pile_in_reach(world, body) else {
        show_item_notice(world, body, "there is nothing to loot here");
        return Ok(CommandOutcome::Continue);
    };
    // Pressing again while the channel runs cancels it.
    if channel::is_channeling(world, body) {
        channel::cancel(world, body, "Cancelled");
        return Ok(CommandOutcome::Continue);
    }
    let shown = world.get::<LootPile>(pile).cloned().expect("a pile");
    if shown.opened_by.is_some() {
        show_item_notice(world, body, "someone else is looting that");
        return Ok(CommandOutcome::Continue);
    }
    let ticks = channel::channel_ticks(world, pile);
    if ticks == 0 {
        open_now(world, body, pile);
    } else {
        let feet = world.get::<Transform>(body).map_or(Vec3::MAX, |transform| {
            world
                .resource::<CharacterSize>()
                .feet(transform.translation)
        });
        channel::begin(world, body, ticks, feet);
    }
    Ok(CommandOutcome::Continue)
}

/// Opens `pile` for `body` now (the effect of a completed loot channel, or at the press inside a
/// safe area); a failure is the player's item notice.
pub(crate) fn open_now(world: &mut World, body: Entity, pile: Entity) {
    let (Some(player), Some(playing)) = (
        world.get::<PlayerId>(body).copied(),
        world.get::<PlayingCharacter>(body).cloned(),
    ) else {
        return;
    };
    let Some(shown) = world.get::<LootPile>(pile).cloned() else {
        return;
    };
    if let Err(why) = open_pile(world, player, body, &playing, pile, &shown) {
        error!("loot: {} cannot open {}: {why}", playing.id.0, shown.title);
        show_item_notice(world, body, "that cannot be opened now");
    }
}

fn open_pile(
    world: &mut World,
    player: retreat_gameplay_api::PlayerId,
    body: Entity,
    playing: &PlayingCharacter,
    pile: Entity,
    shown: &LootPile,
) -> Result<(), String> {
    let config = world.resource::<WorldLootConfig>().clone();
    let mut items = world
        .get::<LootPileContents>(pile)
        .map(|contents| contents.0.clone())
        .unwrap_or_default();
    let new = items.iter().filter(|item| item.uid.0 == 0).count() as u64;
    if new > 0 {
        let mut uids = allocate_item_uids(world, new)?.into_iter();
        for item in items.iter_mut().filter(|item| item.uid.0 == 0) {
            item.uid = uids.next().expect("one uid each");
        }
    }
    let (rows, arranged) = arrange(&items, config.columns, config.min_rows);
    let id = container_id(ContainerKind::Loot, &playing.id);
    // A pile kept in a record (a corpse) is saved there; others in the looter's own part.
    let (record_owner, record_part) = match world.get::<LootPileRecord>(pile) {
        Some(record) => (record.0.owner.clone(), record.0.part.clone()),
        None => (
            character_record_owner(&playing.id),
            LOOT_RECORD_PART.to_string(),
        ),
    };
    let container = ItemContainer {
        id: id.clone(),
        kind: ContainerKind::Loot,
        title: shown.title.clone(),
        layout: ContainerLayout::Grid {
            columns: config.columns,
            rows,
            visible_rows: 0,
        },
        character: playing.id.clone(),
        only_in_safe_area: false,
        drop_command: "loot.put".to_string(),
        record_owner,
        record_part,
    };
    let (seen, _) = read_container(world, &container)?;
    let entity = spawn_container(world, container, player, seen);
    let pile_name = world
        .get::<Name>(pile)
        .map_or(String::new(), |n| n.to_string());
    world.entity_mut(entity).insert(OpenLootPile(pile_name));
    let put = arranged
        .into_iter()
        .map(|(item, at, rotated)| PlacedItem {
            item,
            place: ItemPlace {
                container: id.clone(),
                x: at.x,
                y: at.y,
                rotated,
            },
        })
        .collect();
    if let Err(why) = apply_item_transaction(
        world,
        player,
        ItemTransaction {
            put,
            ..Default::default()
        },
    ) {
        remove_container(world, &id);
        return Err(why);
    }
    if let Some(mut shown) = world.get_mut::<LootPile>(pile) {
        shown.opened_by = Some(playing.id.clone());
    }
    world.write_message(LootPileOpened { pile, body });
    Ok(())
}

/// `loot.close`: a player request.
pub(crate) fn close_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "loot.close".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    if let Some((_, playing)) = playing_body(world, player) {
        close_loot(world, &container_id(ContainerKind::Loot, &playing.id));
    }
    Ok(CommandOutcome::Continue)
}

/// `loot.use` (key `F`): closes the open pile, or opens the one in reach. With no pile in reach of
/// this machine's character the press says nothing: F is every interaction module's key (portals,
/// extraction, hidden doors), so the press was another module's (`loot.open` itself still tells the
/// player there is nothing to loot).
pub(crate) fn use_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let open = own_loot(world).is_some_and(|id| container_entity(world, &id).is_some());
    if !open && own_body(world).is_some_and(|body| pile_in_reach(world, body).is_none()) {
        return Ok(CommandOutcome::Continue);
    }
    // `loot.open` / `loot.close` route themselves (to the server from a client); a handler cannot
    // run another command line, so their handlers are called directly.
    if open {
        close_command(
            world,
            &CommandArgs::new("loot.close", "loot.close", Vec::new()),
        )
    } else {
        open_command(
            world,
            &CommandArgs::new("loot.open", "loot.open", Vec::new()),
        )
    }
}

/// `loot.put <uid> <x> <y> <0|1>`: a drop on the loot window.
pub(crate) fn put_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    put_request(world, args, "loot.put", ContainerKind::Loot)
}

/// The body of this machine's player, if it plays.
fn own_body(world: &mut World) -> Option<Entity> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (body, _) = playing_body(world, player)?;
    Some(body)
}

/// The loot container id of this machine's player, if it plays.
fn own_loot(world: &mut World) -> Option<retreat_gameplay_api::ContainerId> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (_, playing) = playing_body(world, player)?;
    Some(container_id(ContainerKind::Loot, &playing.id))
}

pub(crate) fn assert_open(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let id = own_loot(world).ok_or_else(|| args.failure("this machine's player is not playing"))?;
    if container_entity(world, &id).is_none() {
        return Err(args.failure("no loot is open"));
    }
    Ok(CommandOutcome::Continue)
}

pub(crate) fn assert_closed(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let id = own_loot(world).ok_or_else(|| args.failure("this machine's player is not playing"))?;
    if container_entity(world, &id).is_some() {
        return Err(args.failure("loot is open"));
    }
    Ok(CommandOutcome::Continue)
}

fn live_piles(world: &mut World) -> Vec<(String, LootPile)> {
    let mut piles = world
        .query_filtered::<(&Name, &LootPile), (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let mut found: Vec<(String, LootPile)> = piles
        .iter(world)
        .map(|(name, pile)| (name.to_string(), pile.clone()))
        .collect();
    found.sort_by(|a, b| a.0.cmp(&b.0));
    found
}

/// `assert.loot_piles <count>`.
pub(crate) fn assert_piles(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let piles = live_piles(world);
    if piles.len() != expected {
        let names: Vec<&str> = piles.iter().map(|(name, _)| name.as_str()).collect();
        return Err(args.failure(format!(
            "{} piles ({}), expected {expected}",
            piles.len(),
            names.join(", ")
        )));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.loot_items <pile> <count>`: the pile `loot_<pile>` holds this many items.
pub(crate) fn assert_items(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let pile: String = args.parse(0, "pile")?;
    let expected: u32 = args.parse(1, "count")?;
    let name = loot_pile_entity_name(&pile);
    let found = live_piles(world)
        .into_iter()
        .find(|(found, _)| *found == name)
        .ok_or_else(|| args.failure(format!("there is no pile `{name}`")))?;
    if found.1.items != expected {
        return Err(args.failure(format!(
            "`{name}` holds {} items, expected {expected}",
            found.1.items
        )));
    }
    Ok(CommandOutcome::Continue)
}
