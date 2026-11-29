//! A listing's record (pure: the format and the sale rules, tested in `tests/market`), and reading
//! the world's listings and the market clock from the records.

use bevy::prelude::*;
use retreat_engine_api::serde_json::{Value, json};
use retreat_engine_api::{RecordKey, RecordStore, StoredRecord};
use retreat_gameplay_api::{
    AccountId, CharacterId, ContainerId, GameWorld, GridItem, ItemPlace, ItemUid, PlacedItem,
    container_record, items_from_record,
};

/// The data version of a listing record and of the clock record.
pub const LISTING_RECORD_VERSION: u32 = 1;
/// The part of the market clock.
pub const CLOCK_PART: &str = "clock";

/// One item for sale (record `market/<world>` part `l<uid>`, see the module docs).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Listing {
    /// The listed item (its uid is the listing's id).
    pub item: GridItem,
    pub seller_account: AccountId,
    pub seller_character: CharacterId,
    pub seller_name: String,
    pub price: u64,
    /// Market-clock second at which it stops being offered (then it goes back to the seller's town
    /// chest).
    pub expires_at: u64,
}

/// The record owner of a world's market: `market/<world>`.
pub fn market_record_owner(world: &GameWorld) -> String {
    format!("market/{}", world.0)
}

/// The part of the listing of item `uid`: `l<uid>`.
pub fn listing_part(uid: ItemUid) -> String {
    format!("l{}", uid.0)
}

/// The item uid of a listing part (`None`: not a listing).
pub fn listing_uid(part: &str) -> Option<ItemUid> {
    part.strip_prefix('l')?.parse().ok().map(ItemUid)
}

/// The record data of a listing: the contract's container format (`items`, one item) plus the
/// seller, the price and the end.
pub fn listing_record(listing: &Listing) -> Value {
    let mut data = container_record(&[PlacedItem {
        item: listing.item.clone(),
        place: ItemPlace {
            container: ContainerId("market".to_string()),
            x: 0,
            y: 0,
            rotated: false,
        },
    }]);
    let object = data
        .as_object_mut()
        .expect("the container format is an object");
    object.insert(
        "seller_account".to_string(),
        json!(listing.seller_account.0),
    );
    object.insert(
        "seller_character".to_string(),
        json!(listing.seller_character.0),
    );
    object.insert("seller_name".to_string(), json!(listing.seller_name));
    object.insert("price".to_string(), json!(listing.price));
    object.insert("expires_at".to_string(), json!(listing.expires_at));
    data
}

/// A listing from its record data.
pub fn listing_from_record(data: &Value) -> Result<Listing, String> {
    let item = items_from_record(data, &ContainerId("market".to_string()))?
        .into_iter()
        .next()
        .ok_or("the listing holds no item")?
        .item;
    let text = |key: &str| {
        data.get(key)
            .and_then(Value::as_str)
            .map(str::to_string)
            .ok_or_else(|| format!("the listing has no `{key}`"))
    };
    let number = |key: &str| {
        data.get(key)
            .and_then(Value::as_u64)
            .ok_or_else(|| format!("the listing has no `{key}` number"))
    };
    Ok(Listing {
        item,
        seller_account: AccountId(text("seller_account")?),
        seller_character: CharacterId(text("seller_character")?),
        seller_name: text("seller_name")?,
        price: number("price")?,
        expires_at: number("expires_at")?,
    })
}

/// The fee a seller pays to list at `price` with a fee of `fee_percent` (decided with the user
/// 2026-11-28: paid when listing, kept whether or not it sells), rounded up so every listing with a
/// fee costs at least 1 gold (session choice). Pure.
pub fn listing_fee(price: u64, fee_percent: u64) -> u64 {
    (price * fee_percent).div_ceil(100)
}

/// Whether `listing` is offered at market second `now` (to everyone, its seller included, who may
/// take it back while it is). An ended listing goes back to the seller's town chest by itself.
/// Pure.
pub fn listing_offered(listing: &Listing, now: u64) -> bool {
    now < listing.expires_at
}

/// Every listing of this world's market with its record, by uid (none without records).
pub fn read_listings(world: &World) -> Result<Vec<(Listing, StoredRecord)>, String> {
    let Some(store) = world.get_resource::<RecordStore>() else {
        return Ok(Vec::new());
    };
    let owner = market_record_owner(world.resource::<GameWorld>());
    let parts = store.parts(&owner).map_err(|error| error.to_string())?;
    let mut found = Vec::new();
    for part in parts {
        let Some(uid) = listing_uid(&part) else {
            continue;
        };
        let key = RecordKey::new(owner.clone(), part.clone());
        let Some(record) = store.read(&key).map_err(|error| error.to_string())? else {
            continue;
        };
        record
            .check_not_newer_than(&key, LISTING_RECORD_VERSION)
            .map_err(|error| error.to_string())?;
        match listing_from_record(&record.data) {
            Ok(listing) if listing.item.uid == uid => found.push((listing, record)),
            Ok(_) => error!("market listing {part}: its item has another uid; left out"),
            Err(problem) => error!("market listing {part} cannot be read: {problem}; left out"),
        }
    }
    found.sort_by_key(|(listing, _)| listing.item.uid);
    Ok(found)
}

/// One listing's record now (`None`: gone).
pub fn read_listing(
    world: &World,
    uid: ItemUid,
) -> Result<Option<(Listing, StoredRecord)>, String> {
    let Some(store) = world.get_resource::<RecordStore>() else {
        return Ok(None);
    };
    let key = listing_key(world, uid);
    let Some(record) = store.read(&key).map_err(|error| error.to_string())? else {
        return Ok(None);
    };
    Ok(Some((listing_from_record(&record.data)?, record)))
}

/// The record key of the listing of `uid` in this world's market.
pub fn listing_key(world: &World, uid: ItemUid) -> RecordKey {
    RecordKey::new(
        market_record_owner(world.resource::<GameWorld>()),
        listing_part(uid),
    )
}
