//! `trade.*` requests, the trade each tick (offers seen, the swap, the partner's view, items going
//! back), the per-player state and this machine's panel and HUD line.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, HudStyle, NetInputQueue,
    NetLocalClient, NetPrivateTo, RemoveNetEntity, RetiredEntity, UiHud, UiPanels,
};
use retreat_gameplay_api::{
    CharacterId, ContainerFooter, ContainerId, ContainerKind, ContainerLayout, ItemContainer,
    ItemPlace, ItemTransaction, ItemUid, PlacedItem, PlayerId, PlayingCharacter, Route, SoloPlayer,
    actor, allocate_display_uid, apply_item_transaction, body_of_character, character_record_owner,
    container_entity, container_id, container_items, container_of, deliver_to_town_chest,
    first_free_spot, in_safe_area, is_authority, keep_character_containers, local_player_id,
    move_item, named_entity, playing_body, playing_character_named, playing_characters, refused,
    remove_container, route, route_request, spawn_container, spawn_item, sync_item_privacy,
    ticks_from_seconds,
};

use crate::book::{OfferSeen, TradeBook};
use crate::{
    DirectTradeConfig, PANEL, TRADE_RECORD_PART, TRADE_WIDGET, TradeState, trade_state_name,
};

/// The last refusal or problem of each character and its serial (server only).
#[derive(Resource, Debug, Default)]
pub(crate) struct TradeNotices(pub BTreeMap<CharacterId, (String, u32)>);

/// How many trades each playing character finished (server only; written into its
/// `TradeState::trades_done`, the id of its sound).
#[derive(Resource, Debug, Default)]
pub(crate) struct TradeSwaps(pub BTreeMap<CharacterId, u32>);

/// Whether this machine's player asked for the "Trade" panel (UI state of this machine).
#[derive(Resource, Debug, Default, Clone, Copy, PartialEq, Eq)]
pub(crate) struct PanelWanted(pub bool);

/// Which real offered item a copy in a partner's view shows (server only).
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct OfferCopy(pub ItemUid);

fn offer_id(character: &CharacterId) -> ContainerId {
    container_id(ContainerKind::TradeOffer, character)
}

fn view_id(character: &CharacterId) -> ContainerId {
    container_id(ContainerKind::TradeView, character)
}

fn notify(world: &mut World, character: &CharacterId, text: impl Into<String>) {
    let text = text.into();
    let mut notices = world.resource_mut::<TradeNotices>();
    let entry = notices
        .0
        .entry(character.clone())
        .or_insert((String::new(), 0));
    if !text.is_empty() {
        entry.1 += 1;
    }
    entry.0 = text;
}

/// The character a request acts for, or the answer when there is none.
fn requester(
    world: &mut World,
    args: &CommandArgs,
) -> Result<(Entity, PlayingCharacter), CommandResult> {
    let player = actor(world, args).map_err(Err)?;
    playing_body(world, player)
        .ok_or_else(|| refused(world, args, "you are not playing a character"))
}

fn answer(world: &mut World, character: &CharacterId, result: Result<(), String>) -> CommandResult {
    notify(world, character, result.err().unwrap_or_default());
    Ok(CommandOutcome::Continue)
}

/// `trade.request <name>`.
pub(crate) fn request_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let name: String = args.parse(0, "name")?;
    if !route_request(world, format!("trade.request {name}")) {
        return Ok(CommandOutcome::Continue);
    }
    let (body, me) = match requester(world, args) {
        Ok(found) => found,
        Err(answer) => return answer,
    };
    let result = (|| {
        if !in_safe_area(world, body) {
            return Err("trade in the city".to_string());
        }
        let (other_player, other) = playing_character_named(world, &name)
            .ok_or_else(|| format!("nobody called {name} is playing"))?;
        let (other_body, _) =
            playing_body(world, other_player).ok_or_else(|| format!("{name} is not here"))?;
        if !in_safe_area(world, other_body) {
            return Err(format!("{} is not in the city", other.name));
        }
        if !near_each_other(world, body, other_body) {
            return Err(format!("walk up to {} to trade", other.name));
        }
        let config = world.resource::<DirectTradeConfig>().clone();
        let timestep = world.resource::<Time<Fixed>>().timestep();
        let ticks = ticks_from_seconds(config.request_seconds, timestep).max(1);
        world
            .resource_mut::<TradeBook>()
            .request(&me.id, &other.id, ticks)
    })();
    answer(world, &me.id, result)
}

/// `trade.accept`.
pub(crate) fn accept_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "trade.accept".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let (body, me) = match requester(world, args) {
        Ok(found) => found,
        Err(answer) => return answer,
    };
    let asker = world
        .resource::<TradeBook>()
        .request_for(&me.id)
        .map(|request| request.from.clone());
    let apart = asker
        .and_then(|asker| body_of_character(world, &asker))
        .is_some_and(|(other, _)| !near_each_other(world, body, other));
    let result = if apart {
        Err("walk up to them to trade".to_string())
    } else {
        world.resource_mut::<TradeBook>().accept(&me.id)
    };
    answer(world, &me.id, result)
}

/// `trade.decline`.
pub(crate) fn decline_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "trade.decline".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let (_, me) = match requester(world, args) {
        Ok(found) => found,
        Err(answer) => return answer,
    };
    let result = world.resource_mut::<TradeBook>().decline(&me.id);
    answer(world, &me.id, result)
}

/// `trade.confirm`.
///
/// A client sends the signature of the partner's offer as it shows it (`trade.confirm <signature>`),
/// so a confirmation counts only for the offer the player saw: if the offer changed on the way, the
/// server refuses. Without a signature (a game without a network, a script on the server) it
/// confirms the offers as they are.
pub(crate) fn confirm_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    if args.rest(0).len() > 1 {
        return Err(args.failure("expected at most the offer's signature"));
    }
    let seen: Option<u64> = if args.rest(0).len() == 1 {
        Some(args.parse(0, "offer signature")?)
    } else {
        None
    };
    match route(world) {
        Route::SendToServer => {
            let signature = own_view_signature(world);
            world
                .resource_mut::<NetInputQueue>()
                .push(format!("trade.confirm {signature}"));
            return Ok(CommandOutcome::Continue);
        }
        Route::Ignore => return Ok(CommandOutcome::Continue),
        Route::Decide => {}
    }
    let (_, me) = match requester(world, args) {
        Ok(found) => found,
        Err(answer) => return answer,
    };
    let partner = world
        .resource::<TradeBook>()
        .trade_of(&me.id)
        .and_then(|trade| trade.partner_of(&me.id).cloned());
    let changed = match (seen, &partner) {
        (Some(seen), Some(partner)) => {
            seen != offer_signature(&offer_lines(world, &offer_id(partner)))
        }
        _ => false,
    };
    let result = if changed {
        Err("the offer changed; look again before confirming".to_string())
    } else {
        world.resource_mut::<TradeBook>().confirm(&me.id)
    };
    answer(world, &me.id, result)
}

/// (base, quantity, x, y) of every item in `container`, the facts both machines see of an offer.
fn offer_lines(world: &mut World, container: &ContainerId) -> Vec<(String, u32, u32, u32)> {
    container_items(world, container)
        .into_iter()
        .map(|placed| {
            (
                placed.item.base,
                placed.item.quantity,
                placed.place.x,
                placed.place.y,
            )
        })
        .collect()
}

/// The signature of the partner's offer as this machine's player sees it (its trade view).
fn own_view_signature(world: &mut World) -> u64 {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let Some((_, playing)) = player.and_then(|player| playing_body(world, player)) else {
        return offer_signature(&[]);
    };
    offer_signature(&offer_lines(world, &view_id(&playing.id)))
}

/// A signature of an offer's items (FNV-1a over them, sorted, so the order of reading does not
/// matter). Pure.
pub fn offer_signature(lines: &[(String, u32, u32, u32)]) -> u64 {
    let mut sorted = lines.to_vec();
    sorted.sort();
    let mut hash: u64 = 0xcbf2_9ce4_8422_2325;
    for (base, quantity, x, y) in sorted {
        let text = format!("{base}:{quantity}:{x}:{y};");
        for byte in text.bytes() {
            hash ^= u64::from(byte);
            hash = hash.wrapping_mul(0x0000_0100_0000_01b3);
        }
    }
    hash
}

/// `trade.cancel`.
pub(crate) fn cancel_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "trade.cancel".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let (_, me) = match requester(world, args) {
        Ok(found) => found,
        Err(answer) => return answer,
    };
    let result = world.resource_mut::<TradeBook>().cancel(&me.id);
    if let Ok(partner) = &result {
        notify(world, partner, format!("{} cancelled the trade", me.name));
    }
    answer(world, &me.id, result.map(|_| ()))
}

/// `trade.put <uid> <x> <y> <0|1>`: an item dropped on the "Your offer" window.
pub(crate) fn put_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(4)?;
    let uid: u64 = args.parse(0, "item uid")?;
    let x: u32 = args.parse(1, "x")?;
    let y: u32 = args.parse(2, "y")?;
    let rotated: u8 = args.parse(3, "rotated (0 or 1)")?;
    if rotated > 1 {
        return Err(args.failure("rotated must be 0 or 1"));
    }
    if !route_request(world, format!("trade.put {uid} {x} {y} {rotated}")) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let (_, me) = match requester(world, args) {
        Ok(found) => found,
        Err(answer) => return answer,
    };
    let result = if world.resource::<TradeBook>().trade_of(&me.id).is_none() {
        Err("start a trade first".to_string())
    } else {
        move_item(
            world,
            player,
            ItemUid(uid),
            &offer_id(&me.id),
            x,
            y,
            rotated == 1,
        )
    };
    answer(world, &me.id, result)
}

/// `trade.toggle` (key `T`): shows or hides this machine's "Trade" panel.
pub(crate) fn toggle_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let mut wanted = world.resource_mut::<PanelWanted>();
    wanted.0 = !wanted.0;
    Ok(CommandOutcome::Continue)
}

/// Whether bodies `a` and `b` stand within [`DirectTradeConfig::reach`] of each other.
fn near_each_other(world: &World, a: Entity, b: Entity) -> bool {
    let reach = world.resource::<DirectTradeConfig>().reach;
    match (world.get::<Transform>(a), world.get::<Transform>(b)) {
        (Some(a), Some(b)) => a.translation.xz().distance(b.translation.xz()) <= reach,
        _ => false,
    }
}

/// What an offer holds now.
fn offer_seen(world: &mut World, character: &CharacterId) -> OfferSeen {
    container_items(world, &offer_id(character))
        .into_iter()
        .map(|placed| (placed.item.uid.0, placed.item.quantity))
        .collect()
}

/// Every tick where the game is decided (see the module docs).
pub(crate) fn run_trades(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let config = world.resource::<DirectTradeConfig>().clone();
    keep_character_containers(world, ContainerKind::TradeOffer, |playing| ItemContainer {
        id: offer_id(&playing.id),
        kind: ContainerKind::TradeOffer,
        title: "Your offer".to_string(),
        layout: ContainerLayout::Grid {
            columns: config.columns,
            rows: config.rows,
            visible_rows: 0,
        },
        character: playing.id.clone(),
        only_in_safe_area: true,
        drop_command: "trade.put".to_string(),
        record_owner: character_record_owner(&playing.id),
        record_part: TRADE_RECORD_PART.to_string(),
    });
    let playing = playing_characters(world);
    let in_city: Vec<CharacterId> = playing
        .iter()
        .filter(|(player, _)| {
            playing_body(world, *player).is_some_and(|(body, _)| in_safe_area(world, body))
        })
        .map(|(_, character)| character.id.clone())
        .collect();
    let ended = {
        let mut book = world.resource_mut::<TradeBook>();
        book.tick();
        book.keep_only(&in_city)
    };
    for character in ended {
        if in_city.contains(&character) {
            notify(world, &character, "the trade ended");
        }
    }
    // Traders who walked out of reach of each other end their trade.
    let open = world.resource::<TradeBook>().trades.clone();
    for trade in open {
        let bodies = body_of_character(world, &trade.a).zip(body_of_character(world, &trade.b));
        if bodies.is_some_and(|((a, _), (b, _))| !near_each_other(world, a, b)) {
            let _ = world.resource_mut::<TradeBook>().cancel(&trade.a);
            notify(world, &trade.a, "the trade ended: too far apart");
            notify(world, &trade.b, "the trade ended: too far apart");
        }
    }
    let trades = world.resource::<TradeBook>().trades.clone();
    for trade in trades {
        let a = offer_seen(world, &trade.a);
        let b = offer_seen(world, &trade.b);
        world.resource_mut::<TradeBook>().see_offers(&trade.a, a, b);
        let now = world
            .resource::<TradeBook>()
            .trade_of(&trade.a)
            .cloned()
            .expect("still open");
        if now.both_confirmed() {
            match swap(world, &playing, &now.a, &now.b) {
                Ok(()) => {
                    let _ = world.resource_mut::<TradeBook>().cancel(&now.a);
                    let mut swaps = world.resource_mut::<TradeSwaps>();
                    for character in [&now.a, &now.b] {
                        *swaps.0.entry(character.clone()).or_default() += 1;
                    }
                    notify(world, &now.a, "");
                    notify(world, &now.b, "");
                }
                Err(why) => {
                    world.resource_mut::<TradeBook>().unconfirm(&now.a);
                    notify(world, &now.a, why.clone());
                    notify(world, &now.b, why);
                }
            }
        }
    }
    return_leftovers(world, &playing);
    keep_views(world, &playing);
    keep_states(world, &playing);
    sync_item_privacy(world);
}

/// Moves every item of `a`'s offer into `b`'s bag and back, in one transaction.
fn swap(
    world: &mut World,
    playing: &[(PlayerId, PlayingCharacter)],
    a: &CharacterId,
    b: &CharacterId,
) -> Result<(), String> {
    let name = |id: &CharacterId| {
        playing
            .iter()
            .find(|(_, character)| character.id == *id)
            .map_or(id.0.clone(), |(_, character)| character.name.clone())
    };
    let mut put = Vec::new();
    for (from, to) in [(a, b), (b, a)] {
        let bag_id = container_id(ContainerKind::Bag, to);
        let bag = container_of(world, &bag_id)
            .ok_or_else(|| format!("{}'s bag is not open", name(to)))?;
        let ContainerLayout::Grid { columns, rows, .. } = bag.layout else {
            return Err("a bag is not a grid".to_string());
        };
        let mut placed = container_items(world, &bag_id);
        for offered in container_items(world, &offer_id(from)) {
            let (at, rotated) = first_free_spot(columns, rows, &placed, offered.item.size)
                .ok_or_else(|| {
                    format!("{}'s bag has no room for {}'s offer", name(to), name(from))
                })?;
            let moved = PlacedItem {
                item: offered.item,
                place: ItemPlace {
                    container: bag_id.clone(),
                    x: at.x,
                    y: at.y,
                    rotated,
                },
            };
            placed.push(moved.clone());
            put.push(moved);
        }
    }
    let player = playing
        .iter()
        .find(|(_, character)| character.id == *a)
        .map_or(PlayerId(0), |(player, _)| *player);
    apply_item_transaction(
        world,
        player,
        ItemTransaction {
            put,
            ..Default::default()
        },
    )
}

/// Offers outside a trade go back into the bag (each item as soon as it fits).
fn return_leftovers(world: &mut World, playing: &[(PlayerId, PlayingCharacter)]) {
    for (player, character) in playing {
        if world
            .resource::<TradeBook>()
            .trade_of(&character.id)
            .is_some()
        {
            continue;
        }
        let bag_id = container_id(ContainerKind::Bag, &character.id);
        let Some(bag) = container_of(world, &bag_id) else {
            continue;
        };
        let ContainerLayout::Grid { columns, rows, .. } = bag.layout else {
            continue;
        };
        let offered = container_items(world, &offer_id(&character.id));
        if offered.is_empty() {
            continue;
        }
        let mut placed = container_items(world, &bag_id);
        let mut put = Vec::new();
        // What does not fit back into the bag goes to the account's town chest (so an offer is
        // never extra room to carry; session choice, told to the orchestrator).
        let mut to_chest = Vec::new();
        for item in offered {
            let Some((at, rotated)) = first_free_spot(columns, rows, &placed, item.item.size)
            else {
                to_chest.push(item.item);
                continue;
            };
            {
                let moved = PlacedItem {
                    item: item.item,
                    place: ItemPlace {
                        container: bag_id.clone(),
                        x: at.x,
                        y: at.y,
                        rotated,
                    },
                };
                placed.push(moved.clone());
                put.push(moved);
            }
        }
        for item in to_chest {
            let uid = item.uid.0;
            if let Err(problem) =
                deliver_to_town_chest(world, *player, &character.account, item, Default::default())
            {
                warn!("offered item {uid} cannot go to the town chest yet: {problem}");
            }
        }
        if put.is_empty() {
            continue;
        }
        if let Err(problem) = apply_item_transaction(
            world,
            *player,
            ItemTransaction {
                put,
                ..Default::default()
            },
        ) {
            warn!(
                "the offer of {} cannot go back yet: {problem}",
                character.id.0
            );
        }
    }
}

/// The partner's offer as each trading character sees it, and the offer windows' footers.
fn keep_views(world: &mut World, playing: &[(PlayerId, PlayingCharacter)]) {
    let book = world.resource::<TradeBook>().clone();
    for (player, character) in playing {
        let view = view_id(&character.id);
        let Some(trade) = book.trade_of(&character.id) else {
            remove_container(world, &view);
            if let Some(offer) = container_entity(world, &offer_id(&character.id)) {
                set_footer(
                    world,
                    offer,
                    "Not trading: drag back into the bag".to_string(),
                );
            }
            continue;
        };
        let partner_id = trade
            .partner_of(&character.id)
            .cloned()
            .expect("in this trade");
        let partner_name = playing
            .iter()
            .find(|(_, found)| found.id == partner_id)
            .map_or(partner_id.0.clone(), |(_, found)| found.name.clone());
        if let Some(offer) = container_entity(world, &offer_id(&character.id)) {
            let text = if trade.confirmed(&character.id) {
                "You confirmed".to_string()
            } else {
                "Drag here, then confirm".to_string()
            };
            set_footer(world, offer, text);
        }
        let layout = container_of(world, &offer_id(&partner_id))
            .map(|offer| offer.layout)
            .unwrap_or(ContainerLayout::Grid {
                columns: 6,
                rows: 4,
                visible_rows: 0,
            });
        let entity = match container_entity(world, &view) {
            Some(entity) => entity,
            None => spawn_container(
                world,
                ItemContainer {
                    id: view.clone(),
                    kind: ContainerKind::TradeView,
                    title: format!("{partner_name}'s offer"),
                    layout,
                    character: character.id.clone(),
                    only_in_safe_area: true,
                    drop_command: "trade.put".to_string(),
                    // Not saved (display copies): no record.
                    record_owner: String::new(),
                    record_part: String::new(),
                },
                *player,
                None,
            ),
        };
        let footer = if trade.confirmed(&partner_id) {
            format!("{partner_name} confirmed")
        } else {
            format!("{partner_name} has not confirmed")
        };
        set_footer(world, entity, footer);
        mirror_offer(world, &view, &partner_id, *player);
    }
}

fn set_footer(world: &mut World, entity: Entity, text: String) {
    if world.get::<ContainerFooter>(entity).map(|f| &f.0) != Some(&text) {
        world.entity_mut(entity).insert(ContainerFooter(text));
    }
}

/// Makes view `view` show copies of `partner`'s offer, at the same places.
fn mirror_offer(world: &mut World, view: &ContainerId, partner: &CharacterId, player: PlayerId) {
    let offered = container_items(world, &offer_id(partner));
    let copies: Vec<(Entity, ItemUid)> = world
        .query_filtered::<(Entity, &OfferCopy, &ItemPlace), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .filter(|(_, _, place)| place.container == *view)
        .map(|(entity, copy, _)| (entity, copy.0))
        .collect();
    for (entity, real) in &copies {
        if !offered.iter().any(|placed| placed.item.uid == *real) {
            world.entity_mut(*entity).insert(RemoveNetEntity);
        }
    }
    for placed in offered {
        let place = ItemPlace {
            container: view.clone(),
            ..placed.place.clone()
        };
        match copies.iter().find(|(_, real)| *real == placed.item.uid) {
            Some((entity, _)) => {
                let mut item = placed.item.clone();
                item.uid = world
                    .get::<retreat_gameplay_api::GridItem>(*entity)
                    .map_or(item.uid, |copy| copy.uid);
                if world.get::<retreat_gameplay_api::GridItem>(*entity) != Some(&item) {
                    world.entity_mut(*entity).insert(item);
                }
                if world.get::<ItemPlace>(*entity) != Some(&place) {
                    world.entity_mut(*entity).insert(place);
                }
            }
            None => {
                let real = placed.item.uid;
                let mut item = placed.item;
                item.uid = allocate_display_uid(world);
                let entity = spawn_item(world, PlacedItem { item, place }, player);
                world.entity_mut(entity).insert(OfferCopy(real));
            }
        }
    }
}

/// Every playing character's [`TradeState`], private to its player.
fn keep_states(world: &mut World, playing: &[(PlayerId, PlayingCharacter)]) {
    let book = world.resource::<TradeBook>().clone();
    let name_of = |id: &CharacterId| {
        playing
            .iter()
            .find(|(_, character)| character.id == *id)
            .map_or(id.0.clone(), |(_, character)| character.name.clone())
    };
    let stale: Vec<Entity> = world
        .query_filtered::<(Entity, &TradeState), (Without<RetiredEntity>, Without<RemoveNetEntity>)>()
        .iter(world)
        .filter(|(_, state)| !playing.iter().any(|(_, c)| c.id == state.character))
        .map(|(entity, _)| entity)
        .collect();
    for entity in stale {
        world.entity_mut(entity).insert(RemoveNetEntity);
    }
    let gone: Vec<CharacterId> = world
        .resource::<TradeNotices>()
        .0
        .keys()
        .filter(|id| !playing.iter().any(|(_, c)| c.id == **id))
        .cloned()
        .collect();
    for id in gone {
        world.resource_mut::<TradeNotices>().0.remove(&id);
    }
    world
        .resource_mut::<TradeSwaps>()
        .0
        .retain(|id, _| playing.iter().any(|(_, c)| c.id == *id));
    for (player, character) in playing {
        let trade = book.trade_of(&character.id);
        let partner = trade.and_then(|trade| trade.partner_of(&character.id).cloned());
        let state = TradeState {
            character: character.id.clone(),
            requested_by: book
                .request_for(&character.id)
                .map(|request| name_of(&request.from))
                .unwrap_or_default(),
            partner: partner.as_ref().map(name_of).unwrap_or_default(),
            you_confirmed: trade.is_some_and(|trade| trade.confirmed(&character.id)),
            they_confirmed: trade
                .zip(partner.as_ref())
                .is_some_and(|(trade, partner)| trade.confirmed(partner)),
            notice: world
                .resource::<TradeNotices>()
                .0
                .get(&character.id)
                .map(|(text, _)| text.clone())
                .unwrap_or_default(),
            notice_serial: world
                .resource::<TradeNotices>()
                .0
                .get(&character.id)
                .map_or(0, |(_, serial)| *serial),
            trades_done: world
                .resource::<TradeSwaps>()
                .0
                .get(&character.id)
                .copied()
                .unwrap_or(0),
        };
        let private = NetPrivateTo {
            client_id: player.0,
        };
        match named_entity(world, &trade_state_name(&character.id)) {
            Some(entity) => {
                if world.get::<TradeState>(entity) != Some(&state) {
                    world.entity_mut(entity).insert(state);
                }
                if world.get::<NetPrivateTo>(entity) != Some(&private) {
                    world.entity_mut(entity).insert(private);
                }
            }
            None => {
                world.spawn((Name::new(trade_state_name(&character.id)), state, private));
            }
        }
    }
}

/// The trade's HUD line for `state` (empty: nothing to show). Pure.
pub fn trade_line(state: &TradeState) -> String {
    let mut parts = Vec::new();
    if !state.partner.is_empty() {
        let you = if state.you_confirmed {
            "you confirmed"
        } else {
            "you have not confirmed"
        };
        let they = if state.they_confirmed {
            "confirmed"
        } else {
            "has not confirmed"
        };
        parts.push(format!(
            "Trading with {}: {you}, {} {they}",
            state.partner, state.partner
        ));
    }
    if !state.requested_by.is_empty() {
        parts.push(format!("{} wants to trade", state.requested_by));
    }
    if !state.notice.is_empty() {
        parts.push(state.notice.clone());
    }
    parts.join("  |  ")
}

/// This machine's player's trade state.
fn own_state(world: &mut World) -> Option<TradeState> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (_, playing) = playing_body(world, player)?;
    let entity = named_entity(world, &trade_state_name(&playing.id))?;
    world.get::<TradeState>(entity).cloned()
}

/// Every frame: the panel (asked for, a request waiting or trading) and the HUD line (a notice
/// shows for [`crate::DirectTradeConfig::notice_seconds`]).
pub(crate) fn show_trade(world: &mut World, mut notice_since: Local<Option<(u32, f32)>>) {
    let now = world.resource::<Time<Real>>().elapsed_secs();
    let seconds = world.resource::<DirectTradeConfig>().notice_seconds;
    let mut state = own_state(world);
    if let Some(state) = state.as_mut() {
        if notice_since.is_none_or(|(serial, _)| serial != state.notice_serial) {
            *notice_since = Some((state.notice_serial, now));
        }
        if notice_since.is_some_and(|(_, since)| now - since >= seconds) {
            state.notice.clear();
        }
    }
    let wanted = world.resource::<PanelWanted>().0;
    let visible = state
        .as_ref()
        .is_some_and(|state| wanted || !state.requested_by.is_empty() || !state.partner.is_empty());
    if world.resource::<UiPanels>().is_visible(PANEL) != visible {
        world
            .resource_mut::<UiPanels>()
            .set_visible(PANEL, visible)
            .expect("registered");
    }
    // Only the buttons that do something now: answer a request, or confirm and cancel a trade.
    let requested = state.as_ref().is_some_and(|s| !s.requested_by.is_empty());
    let trading = state.as_ref().is_some_and(|s| !s.partner.is_empty());
    let mut panels = world.resource_mut::<UiPanels>();
    for (entry, show) in [
        ("accept", requested),
        ("decline", requested),
        ("confirm", trading),
        ("cancel", trading),
    ] {
        let shown = panels
            .visible_entries(PANEL)
            .iter()
            .any(|visible| visible.id == entry);
        if shown != show {
            if show {
                panels.show_entry(PANEL, entry).expect("registered");
            } else {
                panels.hide_entry(PANEL, entry).expect("registered");
            }
        }
    }
    // The line steps aside while item windows are open (the trade windows' footers say who
    // confirmed).
    let windows_open = world
        .get_resource::<retreat_engine_api::UiGrids>()
        .is_some_and(|grids| grids.views().next().is_some());
    let line = match &state {
        Some(state) if !windows_open => trade_line(state),
        _ => String::new(),
    };
    let mut hud = world.resource_mut::<UiHud>();
    if !hud.has_text(TRADE_WIDGET, &line) {
        hud.set_text(TRADE_WIDGET, line.clone())
            .expect("registered");
        hud.set_style(
            TRADE_WIDGET,
            HudStyle {
                color: Color::srgb(0.6, 0.9, 1.0),
                panel: Some(Color::srgba(0.0, 0.0, 0.0, 0.55)),
            },
        )
        .expect("registered");
    }
    let shown = !line.is_empty();
    if hud.widget(TRADE_WIDGET).is_some_and(|w| w.visible) != shown {
        hud.set_visible(TRADE_WIDGET, shown).expect("registered");
    }
}

fn state_or_fail(world: &mut World, args: &CommandArgs) -> Result<TradeState, CommandError> {
    own_state(world).ok_or_else(|| {
        args.failure("this machine's player has no trade state (not playing, or not yet sent)")
    })
}

/// `assert.trade_partner <name|nobody>`.
pub(crate) fn assert_partner(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: String = args.parse(0, "name")?;
    let state = state_or_fail(world, args)?;
    let expected = if expected == "nobody" {
        String::new()
    } else {
        expected
    };
    if state.partner.eq_ignore_ascii_case(&expected) {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "trading with `{}`, expected `{expected}`",
            state.partner
        )))
    }
}

/// `assert.trade_offered <count>`: items in the partner's offer as this machine sees it.
pub(crate) fn assert_offered(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let state = state_or_fail(world, args)?;
    let count = container_items(world, &view_id(&state.character)).len();
    if count == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the partner offers {count} items here, expected {expected}"
        )))
    }
}

/// `assert.trade_notice <text...>`.
pub(crate) fn assert_notice(world: &mut World, args: &CommandArgs) -> CommandResult {
    let expected = args.rest(0).join(" ");
    let state = state_or_fail(world, args)?;
    if state.notice == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the trade notice is `{}`, expected `{expected}`",
            state.notice
        )))
    }
}
