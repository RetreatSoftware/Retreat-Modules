//! Gold and shops (crawler plan, phase 5): what `wallet`, `town_chest`, `npc_vendor`, `market` and
//! `direct_trade` share.
//!
//! - **The account's safe balance record** ([`balance_key`], [`read_balance`], [`balance_change`]):
//!   one balance per account in every world (decided with the user 2026-11-28), record
//!   `account/<id>` part `wallet` as `{"balance": n}` (data version 1). The wallet module made it in
//!   phase 2; a vendor sale and a market sale pay into it too, so its key and format live here. A
//!   change is written only if the record is still what was read (every world server shares it).
//! - **Paying is automatic** (decided with the user 2026-11-28): carried gold first, the safe
//!   balance covers the rest ([`pay_gold`]; [`take_gold`] plans taking carried gold from bag
//!   stacks). [`buy_into_bag`] pays and puts the bought item into the bag in one atomic write.
//! - **The account's town chest record** ([`town_chest_key`], contract container format; the
//!   `town_chest` module made it in phase 2): [`deliver_to_town_chest`] puts an item into it in one
//!   atomic write (a market listing that ended goes back there by itself, decided with the user).
//! - **Shops** ([`ShopPrice`], [`ShopTakeRequested`]): a shop (vendor, market) shows its offers as
//!   **display copies** in a container that is not saved (`ContainerKind::is_saved`); each copy has
//!   a [`ShopPrice`]. Dragging one into the bag reaches [`crate::move_item`], which writes a
//!   [`ShopTakeRequested`] instead of moving it; the shop's module reads it in
//!   `GameplaySystems::Items` of the same tick and decides the purchase.
//! - **Display uids** ([`allocate_display_uid`]): copies get ids from a server-local range that is
//!   never saved ([`DISPLAY_UID_BASE`] up), counted in order, so showing a shop never changes the
//!   saved uid counter of real items.

use bevy::prelude::*;
use retreat_engine_api::serde_json::{Value, json};
use retreat_engine_api::{
    NetState, RecordBatch, RecordError, RecordKey, RecordStore, RemoveNetEntity, RetiredEntity,
    StoredRecord,
};
use serde::{Deserialize, Serialize};

use crate::{
    AccountId, CONTAINER_RECORD_VERSION, ContainerId, ContainerKind, ContainerLayout, ExtraRecords,
    GridItem, ItemContainer, ItemPlace, ItemTransaction, ItemUid, PlacedItem, PlayerId,
    PlayingCharacter, Wallet, account_record_owner, apply_item_transaction, container_id,
    container_items, container_key, container_of, container_record, first_free_spot, fits_in_grid,
    items_from_record, named_entity, placed_size, playing_characters, wallet_entity_name,
};

/// The record part of the account's safe balance (the wallet module's id, which made it).
pub const BALANCE_RECORD_PART: &str = "wallet";
/// The data version of the balance record.
pub const BALANCE_RECORD_VERSION: u32 = 1;
/// The record part of the account's town chest (the town_chest module's id, which made it).
pub const TOWN_CHEST_RECORD_PART: &str = "town_chest";
/// The first uid of display copies; real item uids never get near it.
pub const DISPLAY_UID_BASE: u64 = 1 << 62;

/// Where an account's safe balance is saved (every world of the account).
pub fn balance_key(account: &AccountId) -> RecordKey {
    RecordKey::new(account_record_owner(account), BALANCE_RECORD_PART)
}

/// Where an account's town chest is saved (every world of the account).
pub fn town_chest_key(account: &AccountId) -> RecordKey {
    RecordKey::new(account_record_owner(account), TOWN_CHEST_RECORD_PART)
}

/// The saved balance of `account` now and the record it came from (0 and `None` without records
/// or without a record).
pub fn read_balance(
    world: &World,
    account: &AccountId,
) -> Result<(u64, Option<StoredRecord>), String> {
    let Some(store) = world.get_resource::<RecordStore>() else {
        return Ok((0, None));
    };
    let key = balance_key(account);
    let Some(record) = store.read(&key).map_err(|error| error.to_string())? else {
        return Ok((0, None));
    };
    record
        .check_not_newer_than(&key, BALANCE_RECORD_VERSION)
        .map_err(|error| error.to_string())?;
    let balance = record
        .data
        .get("balance")
        .and_then(Value::as_u64)
        .ok_or_else(|| format!("{}: no `balance` number", key.owner))?;
    Ok((balance, Some(record)))
}

/// The record data of a balance.
pub fn balance_record(balance: u64) -> Value {
    json!({ "balance": balance })
}

/// The account's new balance, written only if its record is still `seen`.
pub fn balance_change(
    account: &AccountId,
    seen: Option<StoredRecord>,
    balance: u64,
) -> ExtraRecords {
    ExtraRecords {
        put: vec![(
            balance_key(account),
            BALANCE_RECORD_VERSION,
            balance_record(balance),
        )],
        expect_unchanged: vec![(balance_key(account), seen)],
        delete: Vec::new(),
    }
}

/// Shows `balance` on the wallet of every playing character of `account` here (after a change was
/// saved, so the window does not wait for the next read).
pub fn show_balance(world: &mut World, account: &AccountId, balance: u64) {
    for (_, playing) in playing_characters(world) {
        if playing.account != *account {
            continue;
        }
        if let Some(entity) = named_entity(world, &wallet_entity_name(&playing.id))
            && let Some(mut wallet) = world.get_mut::<Wallet>(entity)
            && wallet.balance != balance
        {
            wallet.balance = balance;
        }
    }
}

/// The price of a display copy in a shop, and a note for its tooltip ("sold by Bob").
#[derive(Component, Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ShopPrice {
    pub gold: u64,
    pub note: String,
}

impl NetState for ShopPrice {
    const ID: &'static str = "gameplay.shop_price";
}

/// "`player` dragged shop copy `copy` from `from` to `(x, y, rotated)` of `to`": written by
/// [`crate::move_item`] (a command), read by the shop's module in `GameplaySystems::Items`.
#[derive(Message, Debug, Clone, PartialEq, Eq)]
pub struct ShopTakeRequested {
    pub player: PlayerId,
    pub copy: ItemUid,
    pub from: ContainerId,
    pub to: ContainerId,
    pub x: u32,
    pub y: u32,
    pub rotated: bool,
}

/// What taking gold from a bag changes: stacks that shrink (new quantity) and stacks that go.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct GoldTaken {
    pub shrunk: Vec<PlacedItem>,
    pub removed: Vec<ItemUid>,
}

/// Plans taking `amount` carried gold (stacks of `gold_base`) from `bag`: the smallest stacks first
/// (then the lowest uid), so as few cells as possible stay taken. `None` when there is not enough.
/// Pure.
pub fn take_gold(bag: &[PlacedItem], gold_base: &str, amount: u64) -> Option<GoldTaken> {
    let mut stacks: Vec<&PlacedItem> = bag
        .iter()
        .filter(|placed| placed.item.base == gold_base)
        .collect();
    if carried_gold(bag, gold_base) < amount {
        return None;
    }
    stacks.sort_by_key(|placed| (placed.item.quantity, placed.item.uid));
    let mut left = amount;
    let mut taken = GoldTaken::default();
    for stack in stacks {
        if left == 0 {
            break;
        }
        let quantity = u64::from(stack.item.quantity);
        if quantity <= left {
            taken.removed.push(stack.item.uid);
            left -= quantity;
        } else {
            let mut shrunk = stack.clone();
            shrunk.item.quantity = (quantity - left) as u32;
            taken.shrunk.push(shrunk);
            left = 0;
        }
    }
    Some(taken)
}

/// How much carried gold `bag` holds.
pub fn carried_gold(bag: &[PlacedItem], gold_base: &str) -> u64 {
    bag.iter()
        .filter(|placed| placed.item.base == gold_base)
        .map(|placed| u64::from(placed.item.quantity))
        .sum()
}

/// How a price is paid (decided with the user: carried gold first, the safe balance covers the
/// rest): `(from carried gold, from the balance)`, or `None` when both together are not enough.
/// Pure.
pub fn split_payment(price: u64, carried: u64, balance: u64) -> Option<(u64, u64)> {
    let from_carried = price.min(carried);
    let from_balance = price - from_carried;
    (from_balance <= balance).then_some((from_carried, from_balance))
}

/// A payment planned by [`pay_gold`]: bag stacks to change, the balance record to write.
#[derive(Debug, Clone, Default)]
pub struct Payment {
    pub taken: GoldTaken,
    pub records: ExtraRecords,
    /// The payer's new balance, when the balance paid part of it.
    pub new_balance: Option<u64>,
}

/// Plans paying `price` for `payer` from its bag's carried gold, then its account's balance (the
/// balance record written only if unchanged). The error is for the player.
pub fn pay_gold(
    world: &mut World,
    payer: &PlayingCharacter,
    price: u64,
    gold_base: &str,
) -> Result<Payment, String> {
    let bag = container_items(world, &container_id(ContainerKind::Bag, &payer.id));
    let carried = carried_gold(&bag, gold_base);
    let (balance, seen) = read_balance(world, &payer.account)?;
    let (from_carried, from_balance) = split_payment(price, carried, balance).ok_or_else(|| {
        format!("that costs {price} gold; you have {carried} carried and {balance} safe")
    })?;
    let taken = take_gold(&bag, gold_base, from_carried).expect("split within what is carried");
    if from_balance == 0 {
        return Ok(Payment {
            taken,
            ..Default::default()
        });
    }
    let left = balance - from_balance;
    Ok(Payment {
        taken,
        records: balance_change(&payer.account, seen, left),
        new_balance: Some(left),
    })
}

/// Adds `more` to `records` (one batch).
pub fn merge_records(records: &mut ExtraRecords, more: ExtraRecords) {
    records.put.extend(more.put);
    records.expect_unchanged.extend(more.expect_unchanged);
    records.delete.extend(more.delete);
}

/// A purchase into the buyer's bag (see [`buy_into_bag`]).
#[derive(Debug, Clone)]
pub struct Purchase {
    /// The bought item, with its real uid.
    pub item: GridItem,
    /// Where the player dropped it in the bag (`None`, or a place it does not fit: the first free
    /// place).
    pub at: Option<(u32, u32, bool)>,
    pub price: u64,
    /// The base of carried gold.
    pub gold_base: String,
    /// More records written in the same batch (a market listing removed, the seller paid).
    pub also: ExtraRecords,
}

/// Pays `purchase.price` ([`pay_gold`]: carried gold first, the balance for the rest) and puts the
/// item into `buyer`'s bag, **in one atomic write** (bag, balance and `purchase.also` together;
/// nothing changes when any part fails). Returns the buyer's new balance when the balance paid. The
/// error is for the player.
pub fn buy_into_bag(
    world: &mut World,
    player: PlayerId,
    buyer: &PlayingCharacter,
    purchase: Purchase,
) -> Result<Option<u64>, String> {
    let bag_id = container_id(ContainerKind::Bag, &buyer.id);
    let bag = container_of(world, &bag_id).ok_or("your bag is not open")?;
    let ContainerLayout::Grid { columns, rows, .. } = bag.layout else {
        return Err("your bag is not a grid".to_string());
    };
    let items = container_items(world, &bag_id);
    let payment = pay_gold(world, buyer, purchase.price, &purchase.gold_base)?;
    let mut records = purchase.also;
    merge_records(&mut records, payment.records);
    let mut put: Vec<PlacedItem> = payment.taken.shrunk;
    let remove: Vec<ItemUid> = payment.taken.removed;
    let remaining: Vec<PlacedItem> = items
        .into_iter()
        .filter(|placed| !remove.contains(&placed.item.uid))
        .collect();
    let size = purchase.item.size;
    let dropped = purchase.at.filter(|(x, y, rotated)| {
        fits_in_grid(
            columns,
            rows,
            &remaining,
            purchase.item.uid,
            UVec2::new(*x, *y),
            placed_size(size, *rotated),
        )
    });
    let (at, rotated) = match dropped {
        Some((x, y, rotated)) => (UVec2::new(x, y), rotated),
        None => first_free_spot(columns, rows, &remaining, size).ok_or("your bag is full")?,
    };
    put.push(PlacedItem {
        item: purchase.item,
        place: ItemPlace {
            container: bag_id,
            x: at.x,
            y: at.y,
            rotated,
        },
    });
    apply_item_transaction(
        world,
        player,
        ItemTransaction {
            put,
            remove,
            records,
        },
    )?;
    if let Some(balance) = payment.new_balance {
        show_balance(world, &buyer.account, balance);
    }
    Ok(payment.new_balance)
}

/// Where an item goes into a town chest holding `items`: at the left, below the lowest item (the
/// chest grows rows below its lowest item, decided in phase 2: no limit, so this always fits). Pure.
pub fn chest_place_below(items: &[PlacedItem]) -> UVec2 {
    let bottom = items
        .iter()
        .map(|placed| placed.place.y + placed_size(placed.item.size, placed.place.rotated).y)
        .max()
        .unwrap_or(0);
    UVec2::new(0, bottom)
}

/// Puts `item` (its own uid) into `account`'s town chest, plus `also`, **in one atomic write**.
/// When the chest is open here (an `ItemContainer` saved at the chest's record), through the item
/// transaction of that container; otherwise straight into its record (only if unchanged), and an
/// open chest in another world reads it again on its own (the town chest's refresh). Fails, changing
/// nothing, when another server wrote the chest or `also`'s records at the same moment.
pub fn deliver_to_town_chest(
    world: &mut World,
    account: &AccountId,
    item: GridItem,
    also: ExtraRecords,
) -> Result<(), String> {
    let key = town_chest_key(account);
    let open = world
        .query_filtered::<(
            &ItemContainer,
            &crate::ContainerRecordSeen,
            Option<&retreat_engine_api::NetPrivateTo>,
        ), (Without<RetiredEntity>, Without<RemoveNetEntity>)>()
        .iter(world)
        .find(|(container, ..)| container_key(container) == key)
        .map(|(container, _, private)| {
            (
                container.id.clone(),
                PlayerId(private.map_or(0, |private| private.client_id)),
            )
        });
    if let Some((id, player)) = open {
        let items = container_items(world, &id);
        let at = chest_place_below(&items);
        return apply_item_transaction(
            world,
            player,
            ItemTransaction {
                put: vec![PlacedItem {
                    item,
                    place: ItemPlace {
                        container: id,
                        x: at.x,
                        y: at.y,
                        rotated: false,
                    },
                }],
                remove: Vec::new(),
                records: also,
            },
        );
    }
    let Some(store) = world.get_resource::<RecordStore>() else {
        return Err("this app has no records".to_string());
    };
    let seen = store.read(&key).map_err(|error| error.to_string())?;
    let chest = ContainerId("chest".to_string());
    let mut items = match &seen {
        Some(record) => items_from_record(&record.data, &chest)?,
        None => Vec::new(),
    };
    let at = chest_place_below(&items);
    items.push(PlacedItem {
        item,
        place: ItemPlace {
            container: chest,
            x: at.x,
            y: at.y,
            rotated: false,
        },
    });
    items.sort_by_key(|placed| placed.item.uid);
    let mut batch = RecordBatch::new().expect_unchanged(key.clone(), seen).put(
        key,
        CONTAINER_RECORD_VERSION,
        container_record(&items),
    );
    for (key, seen) in also.expect_unchanged {
        batch = batch.expect_unchanged(key, seen);
    }
    for (key, version, data) in also.put {
        batch = batch.put(key, version, data);
    }
    for key in also.delete {
        batch = batch.delete(key);
    }
    let mut store = world.resource_mut::<RecordStore>();
    match store.write(batch) {
        Ok(()) => Ok(()),
        Err(RecordError::Conflict { key }) => Err(format!(
            "{key} changed on another server at the same moment; nothing moved"
        )),
        Err(error) => Err(format!("nothing moved: {error}")),
    }
}

/// The next display uid (see the module docs). Server-local and never saved.
pub fn allocate_display_uid(world: &mut World) -> ItemUid {
    #[derive(Resource, Default)]
    struct DisplayUidCounter(u64);
    let mut counter = world
        .remove_resource::<DisplayUidCounter>()
        .unwrap_or_default();
    let uid = ItemUid(DISPLAY_UID_BASE + counter.0);
    counter.0 += 1;
    world.insert_resource(counter);
    uid
}

#[cfg(test)]
mod tests {
    use super::*;

    fn stack(uid: u64, quantity: u32) -> PlacedItem {
        PlacedItem {
            item: GridItem {
                uid: ItemUid(uid),
                base: "gold".to_string(),
                rarity: "common".to_string(),
                affixes: Vec::new(),
                level_requirement: 0,
                quantity,
                size: UVec2::ONE,
            },
            place: ItemPlace {
                container: ContainerId("bag/ada-1".to_string()),
                x: uid as u32,
                y: 0,
                rotated: false,
            },
        }
    }

    #[test]
    fn gold_comes_from_the_smallest_stacks_first() {
        let bag = vec![stack(1, 1000), stack(2, 30), stack(3, 50)];
        let taken = take_gold(&bag, "gold", 60).expect("enough");
        assert_eq!(taken.removed, vec![ItemUid(2)]);
        assert_eq!(taken.shrunk.len(), 1);
        assert_eq!(taken.shrunk[0].item.uid, ItemUid(3));
        assert_eq!(taken.shrunk[0].item.quantity, 20);
        assert_eq!(carried_gold(&bag, "gold"), 1080);
    }

    #[test]
    fn taking_more_gold_than_carried_is_refused() {
        assert_eq!(take_gold(&[stack(1, 10)], "gold", 11), None);
        let all = take_gold(&[stack(1, 10)], "gold", 10).expect("exactly enough");
        assert_eq!(all.removed, vec![ItemUid(1)]);
        assert!(all.shrunk.is_empty());
    }

    #[test]
    fn carried_gold_pays_first_and_the_balance_covers_the_rest() {
        assert_eq!(split_payment(30, 50, 0), Some((30, 0)));
        assert_eq!(split_payment(30, 10, 25), Some((10, 20)));
        assert_eq!(split_payment(30, 0, 30), Some((0, 30)));
        assert_eq!(split_payment(30, 10, 19), None);
        assert_eq!(split_payment(0, 0, 0), Some((0, 0)));
    }

    #[test]
    fn the_balance_record_keeps_the_wallet_format() {
        let key = balance_key(&AccountId("ada".to_string()));
        assert_eq!(key.part, "wallet");
        assert_eq!(balance_record(42), json!({ "balance": 42 }));
        assert_eq!(
            town_chest_key(&AccountId("ada".to_string())).part,
            "town_chest"
        );
    }

    #[test]
    fn a_delivered_item_goes_below_the_lowest_in_the_chest() {
        assert_eq!(chest_place_below(&[]), UVec2::ZERO);
        let mut tall = stack(5, 1);
        tall.item.size = UVec2::new(1, 3);
        tall.place.y = 2;
        assert_eq!(chest_place_below(&[stack(1, 1), tall]), UVec2::new(0, 5));
    }

    #[test]
    fn display_uids_count_up_from_their_own_range() {
        let mut world = World::new();
        assert_eq!(allocate_display_uid(&mut world), ItemUid(DISPLAY_UID_BASE));
        assert_eq!(
            allocate_display_uid(&mut world),
            ItemUid(DISPLAY_UID_BASE + 1)
        );
    }
}
