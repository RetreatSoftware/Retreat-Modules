//! The market window, listing, buying and taking back, the clock and the panel.

use bevy::ecs::message::{MessageCursor, Messages};
use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, NetInputQueue, NetLocalClient,
    RecordKey, RecordStore, RemoveNetEntity, RetiredEntity, UiPanels, serde_json::json,
};
use retreat_gameplay_api::{
    AccountId, CharacterSize, ContainerFooter, ContainerId, ContainerKind, ContainerLayout,
    ExtraRecords, GameWorld, ItemContainer, ItemPlace, ItemTransaction, ItemUid, PlacedItem,
    PlayerId, PlayingCharacter, Purchase, Route, ServiceSpots, ShopPrice, ShopTakeRequested,
    SoloPlayer, actor, allocate_display_uid, apply_item_transaction, arrange_items, balance_change,
    buy_into_bag, clear_item_notice, close_orphan_containers, container_entity, container_id,
    container_items, deliver_to_town_chest, in_safe_area, is_authority, item_entity_name,
    local_player_id, merge_records, named_entity, pay_gold, placed_item, playing_body,
    playing_characters, read_balance, refused, remove_container, route, route_request,
    show_balance, show_item_notice, spawn_container, spawn_item, ticks_from_seconds,
};

use crate::listing::{
    CLOCK_PART, LISTING_RECORD_VERSION, Listing, listing_fee, listing_key, listing_offered,
    listing_record, market_record_owner, read_listing, read_listings,
};
use crate::{MARKET_SPOT_KIND, MarketClock, MarketConfig, MarketListingPrice, PANEL};

/// The most rows the market window grows to.
const MAX_ROWS: u32 = 30;

/// Which listing a display copy shows (server only).
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct ListingCopy(pub ItemUid);

/// Whether `body` stands at a market spot in a safe area.
fn at_market(world: &World, body: Entity) -> bool {
    let Some(transform) = world.get::<Transform>(body) else {
        return false;
    };
    let feet = world
        .resource::<CharacterSize>()
        .feet(transform.translation);
    in_safe_area(world, body)
        && world
            .resource::<ServiceSpots>()
            .near(MARKET_SPOT_KIND, feet)
}

/// The footer of the market window.
fn footer(fee_percent: u64) -> String {
    format!("Drop here to list ({fee_percent}% fee)")
}

/// A refusal is the player's notice (an error only without a playing character).
fn answer(world: &mut World, args: &CommandArgs, result: Result<(), String>) -> CommandResult {
    let player = actor(world, args)?;
    let Some((body, _)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    match result {
        Ok(()) => clear_item_notice(world, body),
        Err(why) => show_item_notice(world, body, why),
    }
    Ok(CommandOutcome::Continue)
}

fn clock_key(world: &World) -> RecordKey {
    RecordKey::new(
        market_record_owner(world.resource::<GameWorld>()),
        CLOCK_PART,
    )
}

/// Every tick where the game is decided: the market clock runs, is read once and saved now and
/// then (see the module docs).
pub(crate) fn run_clock(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let key = clock_key(world);
    if !world.resource::<MarketClock>().loaded {
        let saved = world
            .get_resource::<RecordStore>()
            .and_then(|store| store.read(&key).ok().flatten())
            .and_then(|record| record.data.get("seconds").and_then(|s| s.as_u64()))
            .unwrap_or(0);
        let mut clock = world.resource_mut::<MarketClock>();
        clock.loaded = true;
        clock.seconds = saved as f64;
        clock.saved_at = saved as f64;
    }
    let step = world.resource::<Time<Fixed>>().timestep().as_secs_f64();
    let every = f64::from(world.resource::<MarketConfig>().clock_save_seconds);
    let mut clock = world.resource_mut::<MarketClock>();
    clock.seconds += step;
    if clock.seconds - clock.saved_at < every {
        return;
    }
    clock.saved_at = clock.seconds;
    let seconds = clock.now();
    if let Some(mut store) = world.get_resource_mut::<RecordStore>()
        && let Err(problem) = store.put(key, LISTING_RECORD_VERSION, json!({ "seconds": seconds }))
    {
        error!("the market clock cannot be saved: {problem}");
    }
}

/// `market.open`.
pub(crate) fn open_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "market.open".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    let Some((body, playing)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    let result = open(world, player, body, &playing);
    answer(world, args, result)
}

fn open(
    world: &mut World,
    player: PlayerId,
    body: Entity,
    playing: &PlayingCharacter,
) -> Result<(), String> {
    if !at_market(world, body) {
        return Err("walk up to the market in the city".to_string());
    }
    let id = container_id(ContainerKind::Market, &playing.id);
    if container_entity(world, &id).is_some() {
        return Ok(());
    }
    let columns = world.resource::<MarketConfig>().columns;
    let fee_percent = world.resource::<MarketConfig>().fee_percent;
    let container = ItemContainer {
        id: id.clone(),
        kind: ContainerKind::Market,
        title: "Market".to_string(),
        layout: ContainerLayout::Grid {
            columns,
            rows: 1,
            visible_rows: 0,
        },
        character: playing.id.clone(),
        only_in_safe_area: true,
        drop_command: "market.offer".to_string(),
        // Not saved (display copies): no record.
        record_owner: String::new(),
        record_part: String::new(),
    };
    let entity = spawn_container(world, container, player, None);
    world.entity_mut(entity).insert((
        ContainerFooter(footer(fee_percent)),
        crate::sounds::MarketPurchases::default(),
    ));
    show_listings(world, &id, player, &playing.account)
}

/// Makes the market window `id` of a viewer of `account` show the listings it may see now: copies
/// stay while their listing does (moved if the arrangement changed), new listings get copies,
/// gone ones lose theirs.
fn show_listings(
    world: &mut World,
    id: &ContainerId,
    player: PlayerId,
    account: &AccountId,
) -> Result<(), String> {
    let now = world.resource::<MarketClock>().now();
    let config = world.resource::<MarketConfig>().clone();
    let shown: Vec<Listing> = read_listings(world)?
        .into_iter()
        .map(|(listing, _)| listing)
        .filter(|listing| listing_offered(listing, now))
        .collect();
    let items: Vec<_> = shown.iter().map(|listing| listing.item.clone()).collect();
    let (rows, arranged) = arrange_items(&items, config.columns, 1, MAX_ROWS);
    // The copies there are now, by listing.
    let copies: Vec<(Entity, ListingCopy)> = world
        .query_filtered::<(Entity, &ListingCopy, &ItemPlace), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .filter(|(_, _, place)| place.container == *id)
        .map(|(entity, copy, _)| (entity, *copy))
        .collect();
    for (entity, copy) in &copies {
        if !shown.iter().any(|listing| listing.item.uid == copy.0) {
            world.entity_mut(*entity).insert(RemoveNetEntity);
        }
    }
    for (listing, (_, at, rotated)) in shown.iter().zip(arranged) {
        let place = ItemPlace {
            container: id.clone(),
            x: at.x,
            y: at.y,
            rotated,
        };
        let own = listing.seller_account == *account;
        let note = if own {
            "Your listing (drag out: take back)".to_string()
        } else {
            format!("Sold by {}", listing.seller_name)
        };
        let price = ShopPrice {
            gold: listing.price,
            note,
        };
        match copies.iter().find(|(_, copy)| copy.0 == listing.item.uid) {
            Some((entity, _)) => {
                if world.get::<ItemPlace>(*entity) != Some(&place) {
                    world.entity_mut(*entity).insert(place);
                }
                if world.get::<ShopPrice>(*entity) != Some(&price) {
                    world.entity_mut(*entity).insert(price);
                }
            }
            None => {
                let mut item = listing.item.clone();
                item.uid = allocate_display_uid(world);
                let entity = spawn_item(world, PlacedItem { item, place }, player);
                world
                    .entity_mut(entity)
                    .insert((price, ListingCopy(listing.item.uid)));
            }
        }
    }
    if let Some(entity) = container_entity(world, id)
        && let Some(mut container) = world.get_mut::<ItemContainer>(entity)
        && container.layout
            != (ContainerLayout::Grid {
                columns: config.columns,
                rows,
                visible_rows: 0,
            })
    {
        container.layout = ContainerLayout::Grid {
            columns: config.columns,
            rows,
            visible_rows: 0,
        };
    }
    Ok(())
}

/// `market.close`.
pub(crate) fn close_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "market.close".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    if let Some((_, playing)) = playing_body(world, player) {
        remove_container(world, &container_id(ContainerKind::Market, &playing.id));
    }
    Ok(CommandOutcome::Continue)
}

/// `market.price <gold>` (the price field): this machine's listing price.
pub(crate) fn price_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let gold: u64 = args.parse(0, "price in gold")?;
    world.resource_mut::<MarketListingPrice>().0 = Some(gold);
    Ok(CommandOutcome::Continue)
}

/// `market.offer <uid> <x> <y> <0|1>`: a bag item dropped on the market window; lists it at this
/// machine's listing price (`market.list`).
pub(crate) fn offer_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(4)?;
    let uid: u64 = args.parse(0, "item uid")?;
    let Some(price) = world.resource::<MarketListingPrice>().0 else {
        let player = actor(world, args)?;
        if let Some((body, _)) = playing_body(world, player) {
            show_item_notice(world, body, "type a price and press Enter first");
        }
        return Ok(CommandOutcome::Continue);
    };
    let line = format!("market.list {uid} {price}");
    match route(world) {
        Route::SendToServer => {
            world.resource_mut::<NetInputQueue>().push(line);
            Ok(CommandOutcome::Continue)
        }
        Route::Ignore => Ok(CommandOutcome::Continue),
        Route::Decide => {
            let result = list(world, args, ItemUid(uid), price);
            answer(world, args, result)
        }
    }
}

/// `market.list <uid> <price>`.
pub(crate) fn list_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let uid: u64 = args.parse(0, "item uid")?;
    let price: u64 = args.parse(1, "price in gold")?;
    if !route_request(world, format!("market.list {uid} {price}")) {
        return Ok(CommandOutcome::Continue);
    }
    let result = list(world, args, ItemUid(uid), price);
    answer(world, args, result)
}

fn list(world: &mut World, args: &CommandArgs, uid: ItemUid, price: u64) -> Result<(), String> {
    let player = actor(world, args).map_err(|error| error.to_string())?;
    let (body, playing) = playing_body(world, player).ok_or("you are not playing a character")?;
    if !at_market(world, body) {
        return Err("walk up to the market in the city".to_string());
    }
    let config = world.resource::<MarketConfig>().clone();
    if price == 0 || price > config.max_price {
        return Err(format!("a price is 1 to {} gold", config.max_price));
    }
    let placed = placed_item(world, uid).ok_or_else(|| format!("there is no item {}", uid.0))?;
    if placed.place.container != container_id(ContainerKind::Bag, &playing.id) {
        return Err("list from your bag".to_string());
    }
    if placed.item.base == config.gold_base {
        return Err("gold cannot be listed".to_string());
    }
    let mine = read_listings(world)?
        .into_iter()
        .filter(|(listing, _)| listing.seller_character == playing.id)
        .count();
    if mine >= config.max_listings {
        return Err(format!(
            "you have {mine} listings already (at most {})",
            config.max_listings
        ));
    }
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let lasts =
        ticks_from_seconds(config.listing_seconds, timestep) as f64 * timestep.as_secs_f64();
    let listing = Listing {
        item: placed.item.clone(),
        seller_account: playing.account.clone(),
        seller_character: playing.id.clone(),
        seller_name: playing.name.clone(),
        price,
        expires_at: world.resource::<MarketClock>().now() + lasts as u64,
    };
    let key = listing_key(world, uid);
    // The fee: carried gold first, the safe balance for the rest, in the same batch.
    let fee = listing_fee(price, config.fee_percent);
    let payment = pay_gold(world, &playing, fee, &config.gold_base)?;
    let mut records = ExtraRecords {
        put: vec![(
            key.clone(),
            LISTING_RECORD_VERSION,
            listing_record(&listing),
        )],
        expect_unchanged: vec![(key, None)],
        delete: Vec::new(),
    };
    merge_records(&mut records, payment.records);
    let mut remove = vec![uid];
    remove.extend(payment.taken.removed);
    apply_item_transaction(
        world,
        player,
        ItemTransaction {
            put: payment.taken.shrunk,
            remove,
            records,
        },
    )?;
    if let Some(balance) = payment.new_balance {
        show_balance(world, &playing.account, balance);
    }
    // The seller's own window shows it at once.
    let window = container_id(ContainerKind::Market, &playing.id);
    if container_entity(world, &window).is_some() {
        show_listings(world, &window, player, &playing.account)?;
    }
    Ok(())
}

/// Buys (or takes back) every market copy dragged into a bag this tick.
pub(crate) fn buy_taken_copies(
    world: &mut World,
    mut cursor: Local<MessageCursor<ShopTakeRequested>>,
) {
    let taken: Vec<ShopTakeRequested> = cursor
        .read(world.resource::<Messages<ShopTakeRequested>>())
        .cloned()
        .collect();
    if !is_authority(world) {
        return;
    }
    for take in taken {
        let Some((body, playing)) = playing_body(world, take.player) else {
            continue;
        };
        if take.from != container_id(ContainerKind::Market, &playing.id) {
            continue;
        }
        let result = buy(world, take.player, body, &playing, &take);
        // The window follows the records at once (the listing is gone, or another buyer had it).
        if let Err(problem) = show_listings(world, &take.from, take.player, &playing.account) {
            error!("market window of {}: {problem}", playing.id.0);
        }
        match result {
            Ok(()) => clear_item_notice(world, body),
            Err(why) => show_item_notice(world, body, why),
        }
    }
}

fn buy(
    world: &mut World,
    player: PlayerId,
    body: Entity,
    buyer: &PlayingCharacter,
    take: &ShopTakeRequested,
) -> Result<(), String> {
    if take.to != container_id(ContainerKind::Bag, &buyer.id) {
        return Err("drag it into your bag".to_string());
    }
    if !at_market(world, body) {
        return Err("walk up to the market in the city".to_string());
    }
    let copy = named_entity(world, &item_entity_name(take.copy)).ok_or("that is gone")?;
    let ListingCopy(uid) = *world
        .get::<ListingCopy>(copy)
        .ok_or("that is not a listing")?;
    let (listing, record) = read_listing(world, uid)?.ok_or("someone else bought that")?;
    let key = listing_key(world, uid);
    let mut also = ExtraRecords {
        put: Vec::new(),
        expect_unchanged: vec![(key.clone(), Some(record))],
        delete: vec![key],
    };
    let at = Some((take.x, take.y, take.rotated));
    let gold_base = world.resource::<MarketConfig>().gold_base.clone();
    if listing.seller_account == buyer.account {
        // Taking one's own listing back: free (the balance is not touched, so no record twice).
        return buy_into_bag(
            world,
            player,
            buyer,
            Purchase {
                item: listing.item,
                at,
                price: 0,
                gold_base,
                also,
            },
        )
        .map(|_| ());
    }
    if world.resource::<MarketClock>().now() >= listing.expires_at {
        return Err("that listing has ended".to_string());
    }
    // The whole price goes to the seller (the fee was paid when listing).
    let (seller_balance, seen) = read_balance(world, &listing.seller_account)?;
    let seller_now = seller_balance + listing.price;
    let paid = balance_change(&listing.seller_account, seen, seller_now);
    also.put.extend(paid.put);
    also.expect_unchanged.extend(paid.expect_unchanged);
    buy_into_bag(
        world,
        player,
        buyer,
        Purchase {
            item: listing.item,
            at,
            price: listing.price,
            gold_base,
            also,
        },
    )?;
    crate::sounds::count_purchase(world, &take.from, uid);
    // A seller playing here sees the proceeds at once (offline: at the next login).
    show_balance(world, &listing.seller_account, seller_now);
    Ok(())
}

/// Market windows close when their character walks away or stops playing.
pub(crate) fn close_when_away(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    close_orphan_containers(world, ContainerKind::Market);
    for (id, character) in open_windows(world) {
        let near = playing_characters(world)
            .into_iter()
            .find(|(_, playing)| playing.id == character.id)
            .and_then(|(player, _)| playing_body(world, player))
            .is_some_and(|(body, _)| at_market(world, body));
        if !near {
            remove_container(world, &id);
        }
    }
}

/// Every open market window and its viewer.
fn open_windows(world: &mut World) -> Vec<(ContainerId, PlayingCharacter)> {
    let open: Vec<ItemContainer> = world
        .query_filtered::<&ItemContainer, (Without<RetiredEntity>, Without<RemoveNetEntity>)>()
        .iter(world)
        .filter(|container| container.kind == ContainerKind::Market)
        .cloned()
        .collect();
    let playing = playing_characters(world);
    open.into_iter()
        .filter_map(|container| {
            playing
                .iter()
                .find(|(_, character)| character.id == container.character)
                .map(|(_, character)| (container.id.clone(), character.clone()))
        })
        .collect()
}

/// Open market windows are read again every [`MarketConfig::refresh_seconds`].
pub(crate) fn refresh_windows(world: &mut World, mut ticks: Local<u64>) {
    if !is_authority(world) {
        return;
    }
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let every = ticks_from_seconds(world.resource::<MarketConfig>().refresh_seconds, timestep);
    *ticks += 1;
    if !(*ticks).is_multiple_of(u64::from(every.max(1))) {
        return;
    }
    return_ended_listings(world);
    for (id, character) in open_windows(world) {
        let Some((player, _)) = playing_characters(world)
            .into_iter()
            .find(|(_, playing)| playing.id == character.id)
        else {
            continue;
        };
        if let Err(problem) = show_listings(world, &id, player, &character.account) {
            error!("market window of {}: {problem}", character.id.0);
        }
    }
}

/// Every listing that ended goes back to its seller account's town chest (see the module docs).
fn return_ended_listings(world: &mut World) {
    let now = world.resource::<MarketClock>().now();
    let listings = match read_listings(world) {
        Ok(listings) => listings,
        Err(problem) => {
            error!("the market cannot be read: {problem}");
            return;
        }
    };
    for (listing, record) in listings {
        if listing_offered(&listing, now) {
            continue;
        }
        let key = listing_key(world, listing.item.uid);
        let also = ExtraRecords {
            put: Vec::new(),
            expect_unchanged: vec![(key.clone(), Some(record))],
            delete: vec![key],
        };
        if let Err(problem) = deliver_to_town_chest(
            world,
            PlayerId(0),
            &listing.seller_account,
            listing.item.clone(),
            also,
        ) {
            // Tried again at the next check (nothing moved).
            warn!(
                "the ended listing of item {} cannot go back yet: {problem}",
                listing.item.uid.0
            );
        }
    }
}

/// This machine's player's body and market window id.
fn own_window(world: &mut World) -> Option<(Entity, ContainerId)> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (body, playing) = playing_body(world, player)?;
    Some((body, container_id(ContainerKind::Market, &playing.id)))
}

/// The panel shows at a market spot (Open while closed, Close while open).
pub(crate) fn show_panel_at_market(world: &mut World) {
    let state = own_window(world).map(|(body, id)| {
        let near = at_market(world, body);
        (near, container_entity(world, &id).is_some())
    });
    let (near, open) = state.unwrap_or((false, false));
    // While another service window is open (a trade, a chest) it steps aside unless its own window
    // is open, so the windows fit below the top-right panels in a short view (seen in
    // `network_social_trade_ola.png`, 1264 x 625).
    let busy = match own_window(world) {
        Some((body, _)) => world
            .get::<retreat_gameplay_api::PlayingCharacter>(body)
            .cloned()
            .is_some_and(|playing| {
                retreat_gameplay_api::other_service_window_open(
                    world,
                    &playing.id,
                    ContainerKind::Market,
                )
            }),
        None => false,
    };
    let visible = near && (open || !busy);
    let mut panels = world.resource_mut::<UiPanels>();
    if panels.is_visible(PANEL) != visible {
        panels.set_visible(PANEL, visible).expect("registered");
    }
    for (entry, wanted) in [("open", !open), ("close", open)] {
        let shown = panels
            .visible_entries(PANEL)
            .iter()
            .any(|visible| visible.id == entry);
        if shown != wanted {
            if wanted {
                panels.show_entry(PANEL, entry).expect("registered");
            } else {
                panels.hide_entry(PANEL, entry).expect("registered");
            }
        }
    }
}

/// (base, price) of every copy in this machine's market window.
fn shown_copies(world: &mut World, args: &CommandArgs) -> Result<Vec<(String, u64)>, CommandError> {
    let (_, id) =
        own_window(world).ok_or_else(|| args.failure("this machine's player is not playing"))?;
    if container_entity(world, &id).is_none() {
        return Err(args.failure("the market window is not open"));
    }
    let mut found = Vec::new();
    for placed in container_items(world, &id) {
        let gold = named_entity(world, &item_entity_name(placed.item.uid))
            .and_then(|entity| world.get::<ShopPrice>(entity))
            .map_or(0, |price| price.gold);
        found.push((placed.item.base, gold));
    }
    Ok(found)
}

/// `assert.market_listings <count>`.
pub(crate) fn assert_listings(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let shown = shown_copies(world, args)?;
    if shown.len() == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the market shows {} listings ({shown:?}), expected {expected}",
            shown.len()
        )))
    }
}

/// `assert.market_listed <base> <gold>`.
pub(crate) fn assert_listed(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let base: String = args.parse(0, "base")?;
    let gold: u64 = args.parse(1, "gold")?;
    let shown = shown_copies(world, args)?;
    if shown.contains(&(base.clone(), gold)) {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the market shows {shown:?}, not `{base}` at {gold}"
        )))
    }
}
