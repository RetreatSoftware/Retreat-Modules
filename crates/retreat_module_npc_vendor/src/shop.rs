//! The shop window, buying, selling, paying and the panel.

use bevy::ecs::message::{MessageCursor, Messages};
use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, NetLocalClient, RemoveNetEntity,
    RetiredEntity, UiPanels,
};
use retreat_gameplay_api::{
    CharacterSize, ContainerFooter, ContainerKind, ContainerLayout, GridItem, GridItemCatalog,
    ItemContainer, ItemPlace, ItemTransaction, ItemUid, PlacedItem, PlayerId, PlayingCharacter,
    Purchase, ServiceSpots, ShopPrice, ShopTakeRequested, SoloPlayer, actor, allocate_display_uid,
    allocate_item_uids, apply_item_transaction, arrange_items, balance_change, buy_into_bag,
    clear_item_notice, close_orphan_containers, container_entity, container_id, container_items,
    in_safe_area, is_authority, local_player_id, named_entity, placed_item, playing_body,
    playing_characters, read_balance, refused, remove_container, route_request, show_balance,
    show_item_notice, spawn_container, spawn_item,
};

use crate::{NpcVendorConfig, PANEL, VENDOR_SPOT_KIND, buy_price, sell_price};

/// The most rows the shop window grows to.
const MAX_ROWS: u32 = 20;

/// Whether `body` stands at a vendor spot in a safe area.
fn at_vendor(world: &World, body: Entity) -> bool {
    let Some(transform) = world.get::<Transform>(body) else {
        return false;
    };
    let feet = world
        .resource::<CharacterSize>()
        .feet(transform.translation);
    in_safe_area(world, body)
        && world
            .resource::<ServiceSpots>()
            .near(VENDOR_SPOT_KIND, feet)
}

/// The footer of the shop window.
const FOOTER: &str = "Carried gold first, then the safe balance; drop here to sell";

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

/// `vendor.open`.
pub(crate) fn open_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "vendor.open".to_string()) {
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
    if !at_vendor(world, body) {
        return Err("walk up to the vendor in the city".to_string());
    }
    let id = container_id(ContainerKind::Vendor, &playing.id);
    if container_entity(world, &id).is_some() {
        return Ok(());
    }
    let config = world.resource::<NpcVendorConfig>().clone();
    let catalog = world.resource::<GridItemCatalog>().clone();
    let stock: Vec<GridItem> = config
        .stock
        .iter()
        .filter_map(|entry| {
            let base = catalog.base(&entry.base)?;
            Some(GridItem {
                uid: ItemUid(0),
                base: entry.base.clone(),
                rarity: entry.rarity.clone(),
                affixes: Vec::new(),
                level_requirement: entry.level,
                quantity: 1,
                size: base.size,
            })
        })
        .collect();
    let (rows, arranged) = arrange_items(&stock, config.columns, 1, MAX_ROWS);
    let container = ItemContainer {
        id: id.clone(),
        kind: ContainerKind::Vendor,
        title: "Vendor".to_string(),
        layout: ContainerLayout::Grid {
            columns: config.columns,
            rows,
            visible_rows: 0,
        },
        character: playing.id.clone(),
        only_in_safe_area: true,
        drop_command: "vendor.sell".to_string(),
        // Not saved (display copies): no record.
        record_owner: String::new(),
        record_part: String::new(),
    };
    let entity = spawn_container(world, container, player, None);
    world.entity_mut(entity).insert((
        ContainerFooter(FOOTER.to_string()),
        crate::sounds::VendorPurchases::default(),
    ));
    for (mut item, at, rotated) in arranged {
        item.uid = allocate_display_uid(world);
        let price = buy_price(&config, &item).unwrap_or(0);
        let copy = spawn_item(
            world,
            PlacedItem {
                item,
                place: ItemPlace {
                    container: id.clone(),
                    x: at.x,
                    y: at.y,
                    rotated,
                },
            },
            player,
        );
        world.entity_mut(copy).insert(ShopPrice {
            gold: price,
            note: String::new(),
        });
    }
    Ok(())
}

/// `vendor.close`.
pub(crate) fn close_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "vendor.close".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let player = actor(world, args)?;
    if let Some((_, playing)) = playing_body(world, player) {
        remove_container(world, &container_id(ContainerKind::Vendor, &playing.id));
    }
    Ok(CommandOutcome::Continue)
}

/// `vendor.sell <uid> <x> <y> <0|1>`: a bag item dropped on the shop window.
pub(crate) fn sell_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(4)?;
    let uid: u64 = args.parse(0, "item uid")?;
    let x: u32 = args.parse(1, "x")?;
    let y: u32 = args.parse(2, "y")?;
    let rotated: u8 = args.parse(3, "rotated (0 or 1)")?;
    if !route_request(world, format!("vendor.sell {uid} {x} {y} {rotated}")) {
        return Ok(CommandOutcome::Continue);
    }
    let result = sell(world, args, ItemUid(uid));
    answer(world, args, result)
}

fn sell(world: &mut World, args: &CommandArgs, uid: ItemUid) -> Result<(), String> {
    let player = actor(world, args).map_err(|error| error.to_string())?;
    let (body, playing) = playing_body(world, player).ok_or("you are not playing a character")?;
    if !at_vendor(world, body) {
        return Err("walk up to the vendor in the city".to_string());
    }
    let placed = placed_item(world, uid).ok_or_else(|| format!("there is no item {}", uid.0))?;
    if placed.place.container != container_id(ContainerKind::Bag, &playing.id) {
        return Err("sell from your bag".to_string());
    }
    let config = world.resource::<NpcVendorConfig>().clone();
    let price = sell_price(&config, &placed.item).ok_or("the vendor does not buy that")?;
    let (balance, seen) = read_balance(world, &playing.account)?;
    let new_balance = balance + price;
    apply_item_transaction(
        world,
        player,
        ItemTransaction {
            put: Vec::new(),
            remove: vec![uid],
            records: balance_change(&playing.account, seen, new_balance),
        },
    )?;
    show_balance(world, &playing.account, new_balance);
    Ok(())
}

/// Buys every shop copy dragged into a bag this tick (see the module docs).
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
        if take.from != container_id(ContainerKind::Vendor, &playing.id) {
            continue;
        }
        match buy(world, take.player, body, &playing, &take) {
            Ok(()) => clear_item_notice(world, body),
            Err(why) => show_item_notice(world, body, why),
        }
    }
}

fn buy(
    world: &mut World,
    player: PlayerId,
    body: Entity,
    playing: &PlayingCharacter,
    take: &ShopTakeRequested,
) -> Result<(), String> {
    if take.to != container_id(ContainerKind::Bag, &playing.id) {
        return Err("drag it into your bag to buy it".to_string());
    }
    if !at_vendor(world, body) {
        return Err("walk up to the vendor in the city".to_string());
    }
    let copy = placed_item(world, take.copy).ok_or("that is no longer offered")?;
    let entity = named_entity(world, &retreat_gameplay_api::item_entity_name(take.copy))
        .ok_or("that is no longer offered")?;
    let price = world
        .get::<ShopPrice>(entity)
        .map(|price| price.gold)
        .ok_or("that has no price")?;
    let mut item = copy.item;
    item.uid = *allocate_item_uids(world, 1)?
        .first()
        .expect("one uid was asked for");
    let gold_base = world.resource::<NpcVendorConfig>().gold_base.clone();
    let bought = item.uid;
    buy_into_bag(
        world,
        player,
        playing,
        Purchase {
            item,
            at: Some((take.x, take.y, take.rotated)),
            price,
            gold_base,
            also: Default::default(),
        },
    )?;
    crate::sounds::count_purchase(world, &take.from, bought);
    Ok(())
}

/// Shops close when their character walks away from the vendor or stops playing.
pub(crate) fn close_when_away(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    close_orphan_containers(world, ContainerKind::Vendor);
    let open: Vec<ItemContainer> = world
        .query_filtered::<&ItemContainer, (Without<RetiredEntity>, Without<RemoveNetEntity>)>()
        .iter(world)
        .filter(|container| container.kind == ContainerKind::Vendor)
        .cloned()
        .collect();
    let playing = playing_characters(world);
    for container in open {
        let near = playing
            .iter()
            .find(|(_, character)| character.id == container.character)
            .and_then(|(player, _)| playing_body(world, *player))
            .is_some_and(|(body, _)| at_vendor(world, body));
        if !near {
            remove_container(world, &container.id);
        }
    }
}

/// This machine's player's body and shop id.
fn own_shop(world: &mut World) -> Option<(Entity, retreat_gameplay_api::ContainerId)> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (body, playing) = playing_body(world, player)?;
    Some((body, container_id(ContainerKind::Vendor, &playing.id)))
}

/// The panel shows at a vendor (Open while the shop is closed, Close while open).
pub(crate) fn show_panel_at_vendor(world: &mut World) {
    let state = own_shop(world).map(|(body, id)| {
        let near = at_vendor(world, body);
        (near, container_entity(world, &id).is_some())
    });
    let (near, open) = state.unwrap_or((false, false));
    // While another service window is open (a trade, a chest) it steps aside unless its own window
    // is open, so the windows fit below the top-right panels in a short view (seen in
    // `network_social_trade_ola.png`, 1264 x 625).
    let busy = match own_shop(world) {
        Some((body, _)) => world
            .get::<retreat_gameplay_api::PlayingCharacter>(body)
            .cloned()
            .is_some_and(|playing| {
                retreat_gameplay_api::other_service_window_open(
                    world,
                    &playing.id,
                    ContainerKind::Vendor,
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

fn shop_or_fail(
    world: &mut World,
    args: &CommandArgs,
) -> Result<retreat_gameplay_api::ContainerId, CommandError> {
    own_shop(world)
        .map(|(_, id)| id)
        .ok_or_else(|| args.failure("this machine's player is not playing"))
}

/// `assert.vendor_open`.
pub(crate) fn assert_open(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let id = shop_or_fail(world, args)?;
    if container_entity(world, &id).is_none() {
        return Err(args.failure("the shop is not open"));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.vendor_closed`.
pub(crate) fn assert_closed(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let id = shop_or_fail(world, args)?;
    if container_entity(world, &id).is_some() {
        return Err(args.failure("the shop is open"));
    }
    Ok(CommandOutcome::Continue)
}

/// `assert.vendor_price <base> <gold>`.
pub(crate) fn assert_price(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(2)?;
    let base: String = args.parse(0, "base")?;
    let gold: u64 = args.parse(1, "gold")?;
    let id = shop_or_fail(world, args)?;
    let mut prices = Vec::new();
    for placed in container_items(world, &id) {
        if placed.item.base != base {
            continue;
        }
        if let Some(entity) = named_entity(
            world,
            &retreat_gameplay_api::item_entity_name(placed.item.uid),
        ) && let Some(price) = world.get::<ShopPrice>(entity)
        {
            prices.push(price.gold);
        }
    }
    if prices.contains(&gold) {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the shop shows `{base}` at {prices:?}, expected {gold}"
        )))
    }
}
