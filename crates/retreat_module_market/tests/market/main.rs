//! The market with only Bevy and the contract crates: the listing record and fee rules (pure), and
//! the module on servers sharing one record store: listing with its fee in one atomic write, a
//! listing bought while its seller is offline (the whole price in the seller account's saved
//! balance), carried gold first and the balance for the rest, taking one's own listing back (the
//! fee kept), ended listings going back to the town chest by themselves (closed and open), two
//! buyers for one listing, and a server restart (the records and the clock come back). A hand-made
//! bag stands in for the bag module.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetCommandSender, RecordKey, RecordStore, RemoveNetEntity,
    SharedMemoryRecordBackend, SimulationRng, run_command_line, serde_json::json,
};
use retreat_gameplay_api::*;
use retreat_module_market::*;

fn catalog() -> GridItemCatalog {
    let base = |id: &str, size: UVec2, max_stack: u32| ItemBase {
        id: id.to_string(),
        name: id.to_string(),
        size,
        max_stack,
        color: [0.5; 3],
        ..Default::default()
    };
    GridItemCatalog {
        bases: vec![
            base("short_sword", UVec2::new(1, 3), 1),
            base("gold", UVec2::ONE, 1000),
        ],
        rarities: vec![ItemRarity {
            id: "common".to_string(),
            name: "Common".to_string(),
            weight: 1,
            affixes: (0, 0),
            color: [1.0; 3],
        }],
        affixes: Vec::new(),
    }
}

fn character(name: &str) -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId(format!("{}-1", name.to_lowercase())),
        name: name.to_string(),
        account: AccountId(name.to_lowercase()),
    }
}

/// A world server "dev" on `store`.
fn app_on(store: RecordStore) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(store)
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(catalog())
        .insert_resource(MarketConfig {
            fee_percent: 10,
            listing_seconds: 2.0,
            clock_save_seconds: 0.5,
            refresh_seconds: 0.1,
            ..MarketConfig::default()
        })
        .add_plugins(MarketModulePlugin);
    app.world_mut()
        .insert_resource(GameWorld("dev".to_string()));
    app.world_mut()
        .insert_resource(ServiceSpots(vec![ServiceSpot {
            kind: MARKET_SPOT_KIND.to_string(),
            position: Vec3::ZERO,
            radius: 2.0,
        }]));
    app
}

fn on(shared: &SharedMemoryRecordBackend) -> RecordStore {
    RecordStore::new(Box::new(shared.clone()))
}

fn bag_of(name: &str) -> ContainerId {
    container_id(ContainerKind::Bag, &character(name).id)
}

/// `name` playing as `player`, at the market, with a hand-made 4 x 4 bag read from its record and
/// `gold` more gold.
fn start(app: &mut App, player: u32, name: &str, gold: u32) -> Entity {
    let playing = character(name);
    let body = app
        .world_mut()
        .spawn((
            Name::new(format!("character_{}_1", playing.id.0)),
            PlayerId(player),
            playing.clone(),
            Transform::from_xyz(0.0, 0.6, 0.0),
        ))
        .id();
    open_container(
        app.world_mut(),
        ItemContainer {
            id: bag_of(name),
            kind: ContainerKind::Bag,
            title: "Bag".to_string(),
            layout: ContainerLayout::Grid {
                columns: 4,
                rows: 4,
                visible_rows: 0,
            },
            character: playing.id.clone(),
            only_in_safe_area: false,
            drop_command: "bag.put".to_string(),
            record_owner: character_record_owner(&playing.id),
            record_part: "bag".to_string(),
        },
        PlayerId(player),
    )
    .unwrap();
    if gold > 0 {
        add_to_container(
            app.world_mut(),
            PlayerId(player),
            &bag_of(name),
            NewItems {
                unique: Vec::new(),
                stack: Some(("gold".to_string(), gold)),
            },
            ExtraRecords::default(),
        )
        .unwrap();
    }
    body
}

/// `name` stops playing: its body and bag leave the world (their records stay).
fn stop(app: &mut App, body: Entity, name: &str) {
    remove_container(app.world_mut(), &bag_of(name));
    app.world_mut().entity_mut(body).despawn();
    tick(app);
}

fn give_sword(app: &mut App, player: u32, name: &str) -> ItemUid {
    add_to_container(
        app.world_mut(),
        PlayerId(player),
        &bag_of(name),
        NewItems {
            unique: vec![GridItem {
                uid: ItemUid(0),
                base: "short_sword".to_string(),
                rarity: "common".to_string(),
                affixes: Vec::new(),
                level_requirement: 1,
                quantity: 1,
                size: UVec2::new(1, 3),
            }],
            stack: None,
        },
        ExtraRecords::default(),
    )
    .unwrap()[0]
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
    let removed: Vec<Entity> = app
        .world_mut()
        .query_filtered::<Entity, With<RemoveNetEntity>>()
        .iter(app.world())
        .collect();
    for entity in removed {
        app.world_mut().despawn(entity);
    }
}

fn send(app: &mut App, player: u32, line: &str) {
    app.world_mut()
        .insert_resource(NetCommandSender(Some(player)));
    run_command_line(app.world_mut(), line).unwrap();
    app.world_mut().insert_resource(NetCommandSender(None));
    tick(app);
}

fn notice(app: &App, body: Entity) -> String {
    app.world()
        .get::<ItemNotice>(body)
        .map_or(String::new(), |n| n.text.clone())
}

fn bases_in_bag(app: &mut App, name: &str) -> Vec<(String, u32)> {
    let mut found: Vec<(String, u32)> = container_items(app.world_mut(), &bag_of(name))
        .into_iter()
        .map(|placed| (placed.item.base, placed.item.quantity))
        .collect();
    found.sort();
    found
}

fn balance_of(app: &App, name: &str) -> Option<u64> {
    app.world()
        .resource::<RecordStore>()
        .read(&balance_key(&character(name).account))
        .unwrap()
        .and_then(|record| record.data.get("balance").and_then(|b| b.as_u64()))
}

/// The copies in `name`'s market window: (copy uid, base, price).
fn window(app: &mut App, name: &str) -> Vec<(ItemUid, String, u64)> {
    let id = container_id(ContainerKind::Market, &character(name).id);
    let mut found = Vec::new();
    for placed in container_items(app.world_mut(), &id) {
        let price = named_entity(app.world_mut(), &item_entity_name(placed.item.uid))
            .and_then(|entity| app.world().get::<ShopPrice>(entity).map(|p| p.gold))
            .unwrap_or(0);
        found.push((placed.item.uid, placed.item.base, price));
    }
    found
}

fn drag_into_bag(app: &mut App, player: u32, name: &str, copy: ItemUid) {
    move_item(
        app.world_mut(),
        PlayerId(player),
        copy,
        &bag_of(name),
        2,
        0,
        false,
    )
    .unwrap();
    tick(app);
}

// ---- Pure rules ----

#[test]
fn a_listing_record_keeps_the_item_the_seller_the_price_and_the_end() {
    let listing = Listing {
        item: GridItem {
            uid: ItemUid(42),
            base: "short_sword".to_string(),
            rarity: "common".to_string(),
            affixes: vec![RolledAffix {
                affix: "strength".to_string(),
                value: 3,
            }],
            level_requirement: 2,
            quantity: 1,
            size: UVec2::new(1, 3),
        },
        seller_account: AccountId("ada".to_string()),
        seller_character: CharacterId("ada-1".to_string()),
        seller_name: "Ada".to_string(),
        price: 120,
        expires_at: 3600,
    };
    let record = listing_record(&listing);
    assert_eq!(listing_from_record(&record), Ok(listing.clone()));
    assert_eq!(listing_part(ItemUid(42)), "l42");
    assert_eq!(listing_uid("l42"), Some(ItemUid(42)));
    assert_eq!(listing_uid("clock"), None);
    assert_eq!(
        market_record_owner(&GameWorld("dev".to_string())),
        "market/dev"
    );
    assert!(listing_offered(&listing, 3599));
    assert!(!listing_offered(&listing, 3600), "ended");
}

#[test]
fn the_listing_fee_is_a_percent_of_the_price_rounded_up() {
    assert_eq!(listing_fee(120, 5), 6);
    assert_eq!(listing_fee(50, 5), 3, "2.5 rounds up");
    assert_eq!(
        listing_fee(1, 5),
        1,
        "every listing with a fee costs at least 1"
    );
    assert_eq!(listing_fee(100, 0), 0);
}

// ---- The module ----

/// The town chest record of `name`'s account: the bases in it.
fn chest_of(app: &App, name: &str) -> Vec<String> {
    app.world()
        .resource::<RecordStore>()
        .read(&town_chest_key(&character(name).account))
        .unwrap()
        .map(|record| {
            record.data["items"]
                .as_array()
                .unwrap()
                .iter()
                .map(|item| item["base"].as_str().unwrap().to_string())
                .collect()
        })
        .unwrap_or_default()
}

#[test]
fn an_offline_sellers_listing_is_bought_and_the_whole_price_waits_in_the_balance() {
    let mut app = app_on(RecordStore::in_memory());
    let ada = start(&mut app, 0, "Ada", 20);
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, "market.open");
    send(&mut app, 0, &format!("market.list {} 120", sword.0));
    assert_eq!(notice(&app, ada), "");
    assert_eq!(
        bases_in_bag(&mut app, "Ada"),
        vec![("gold".to_string(), 8)],
        "the sword left the bag and the 10% fee (12) was paid, in one write"
    );
    assert_eq!(window(&mut app, "Ada").len(), 1, "her own listing shows");
    let listing = app
        .world()
        .resource::<RecordStore>()
        .read(&RecordKey::new("market/dev", listing_part(sword)))
        .unwrap()
        .expect("the listing record");
    assert_eq!(listing.data["price"], json!(120));
    let saved_bag = app
        .world()
        .resource::<RecordStore>()
        .read(&RecordKey::new("character/ada-1", "bag"))
        .unwrap()
        .unwrap();
    assert_eq!(saved_bag.data["items"][0]["quantity"], json!(8));
    // Ada logs out; Bob buys with carried gold.
    stop(&mut app, ada, "Ada");
    let bob = start(&mut app, 1, "Bob", 200);
    send(&mut app, 1, "market.open");
    let copies = window(&mut app, "Bob");
    assert_eq!(copies.len(), 1);
    assert_eq!((copies[0].1.as_str(), copies[0].2), ("short_sword", 120));
    drag_into_bag(&mut app, 1, "Bob", copies[0].0);
    assert_eq!(notice(&app, bob), "");
    assert_eq!(
        bases_in_bag(&mut app, "Bob"),
        vec![("gold".to_string(), 80), ("short_sword".to_string(), 1)]
    );
    let bought = container_items(app.world_mut(), &bag_of("Bob"))
        .into_iter()
        .find(|placed| placed.item.base == "short_sword")
        .unwrap();
    assert_eq!(bought.item.uid, sword, "the same item");
    assert_eq!(balance_of(&app, "Ada"), Some(120), "the whole price");
    assert!(
        app.world()
            .resource::<RecordStore>()
            .read(&RecordKey::new("market/dev", listing_part(sword)))
            .unwrap()
            .is_none()
    );
    assert!(window(&mut app, "Bob").is_empty());
}

#[test]
fn carried_gold_pays_first_and_the_balance_covers_the_rest() {
    let mut app = app_on(RecordStore::in_memory());
    let ada = start(&mut app, 0, "Ada", 5);
    let sword = give_sword(&mut app, 0, "Ada");
    // The fee (5) from carried gold.
    send(&mut app, 0, &format!("market.list {} 50", sword.0));
    assert_eq!(notice(&app, ada), "");
    assert!(bases_in_bag(&mut app, "Ada").is_empty());
    let bob = start(&mut app, 1, "Bob", 10);
    send(&mut app, 1, "market.open");
    let copy = window(&mut app, "Bob")[0].0;
    drag_into_bag(&mut app, 1, "Bob", copy);
    assert_eq!(
        notice(&app, bob),
        "that costs 50 gold; you have 10 carried and 0 safe"
    );
    app.world_mut()
        .resource_mut::<RecordStore>()
        .put(
            balance_key(&character("Bob").account),
            1,
            json!({ "balance": 70 }),
        )
        .unwrap();
    drag_into_bag(&mut app, 1, "Bob", copy);
    assert_eq!(notice(&app, bob), "");
    assert_eq!(
        balance_of(&app, "Bob"),
        Some(30),
        "10 carried, 40 from the balance"
    );
    assert_eq!(balance_of(&app, "Ada"), Some(50));
    assert_eq!(
        bases_in_bag(&mut app, "Bob"),
        vec![("short_sword".to_string(), 1)]
    );
}

#[test]
fn listing_needs_the_market_a_price_the_fee_and_no_gold() {
    let mut app = app_on(RecordStore::in_memory());
    let ada = start(&mut app, 0, "Ada", 50);
    let sword = give_sword(&mut app, 0, "Ada");
    let gold = container_items(app.world_mut(), &bag_of("Ada"))
        .into_iter()
        .find(|placed| placed.item.base == "gold")
        .unwrap()
        .item
        .uid;
    send(&mut app, 0, &format!("market.list {} 0", sword.0));
    assert_eq!(notice(&app, ada), "a price is 1 to 1000000 gold");
    send(&mut app, 0, &format!("market.list {} 10", gold.0));
    assert_eq!(notice(&app, ada), "gold cannot be listed");
    send(&mut app, 0, &format!("market.list {} 1000", sword.0));
    assert_eq!(
        notice(&app, ada),
        "that costs 100 gold; you have 50 carried and 0 safe"
    );
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(10.0, 0.6, 0.0));
    send(&mut app, 0, &format!("market.list {} 10", sword.0));
    assert_eq!(notice(&app, ada), "walk up to the market in the city");
    assert_eq!(bases_in_bag(&mut app, "Ada").len(), 2, "nothing listed");
}

#[test]
fn a_character_has_at_most_max_listings() {
    let mut app = app_on(RecordStore::in_memory());
    app.insert_resource(MarketConfig {
        max_listings: 1,
        fee_percent: 10,
        listing_seconds: 2.0,
        clock_save_seconds: 0.5,
        refresh_seconds: 0.1,
        ..MarketConfig::default()
    });
    let ada = start(&mut app, 0, "Ada", 50);
    let first = give_sword(&mut app, 0, "Ada");
    let second = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, &format!("market.list {} 30", first.0));
    assert_eq!(notice(&app, ada), "");
    send(&mut app, 0, &format!("market.list {} 30", second.0));
    assert_eq!(notice(&app, ada), "you have 1 listings already (at most 1)");
    assert!(
        placed_item(app.world_mut(), second).is_some(),
        "still in the bag"
    );
}

#[test]
fn the_offer_drop_lists_at_this_machines_price() {
    let mut app = app_on(RecordStore::in_memory());
    let ada = start(&mut app, 0, "Ada", 10);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, &format!("market.offer {} 0 0 0", sword.0));
    assert_eq!(notice(&app, ada), "type a price and press Enter first");
    run_command_line(app.world_mut(), "market.price 75").unwrap();
    send(&mut app, 0, "market.open");
    send(&mut app, 0, &format!("market.offer {} 0 0 0", sword.0));
    assert_eq!(notice(&app, ada), "");
    run_command_line(app.world_mut(), "assert.market_listed short_sword 75").unwrap();
    run_command_line(app.world_mut(), "assert.market_listings 1").unwrap();
    assert_eq!(
        bases_in_bag(&mut app, "Ada"),
        vec![("gold".to_string(), 2)],
        "the fee was 8"
    );
}

#[test]
fn a_sellers_own_listing_comes_back_free_and_the_fee_stays_paid() {
    let mut app = app_on(RecordStore::in_memory());
    let ada = start(&mut app, 0, "Ada", 9);
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, "market.open");
    send(&mut app, 0, &format!("market.list {} 90", sword.0));
    assert!(
        bases_in_bag(&mut app, "Ada").is_empty(),
        "the fee took the 9 gold"
    );
    let copies = window(&mut app, "Ada");
    drag_into_bag(&mut app, 0, "Ada", copies[0].0);
    assert_eq!(notice(&app, ada), "");
    assert_eq!(
        bases_in_bag(&mut app, "Ada"),
        vec![("short_sword".to_string(), 1)],
        "back, and the fee is not returned"
    );
    assert_eq!(balance_of(&app, "Ada"), None, "taking back pays nothing");
}

#[test]
fn an_ended_listing_goes_back_to_the_sellers_town_chest_by_itself() {
    let mut app = app_on(RecordStore::in_memory());
    let ada = start(&mut app, 0, "Ada", 20);
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, &format!("market.list {} 90", sword.0));
    assert_eq!(notice(&app, ada), "");
    // Ada logs out; the listing ends after two seconds of market time.
    stop(&mut app, ada, "Ada");
    start(&mut app, 1, "Bob", 500);
    send(&mut app, 1, "market.open");
    assert_eq!(window(&mut app, "Bob").len(), 1);
    for _ in 0..150 {
        tick(&mut app);
    }
    assert!(window(&mut app, "Bob").is_empty(), "no longer offered");
    assert_eq!(
        chest_of(&app, "Ada"),
        vec!["short_sword"],
        "in Ada's account chest"
    );
    assert!(
        app.world()
            .resource::<RecordStore>()
            .read(&RecordKey::new("market/dev", listing_part(sword)))
            .unwrap()
            .is_none(),
        "the listing is gone in the same write"
    );
}

#[test]
fn an_ended_listing_joins_an_open_town_chest_below_its_items() {
    let mut app = app_on(RecordStore::in_memory());
    start(&mut app, 0, "Ada", 20);
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, &format!("market.list {} 90", sword.0));
    // Ada's chest is open here (a hand-made one at the account's chest record) holding a sword.
    let chest = container_id(ContainerKind::Chest, &character("Ada").id);
    spawn_container(
        app.world_mut(),
        ItemContainer {
            id: chest.clone(),
            kind: ContainerKind::Chest,
            title: "Town chest".to_string(),
            layout: ContainerLayout::Grid {
                columns: 10,
                rows: 8,
                visible_rows: 6,
            },
            character: character("Ada").id,
            only_in_safe_area: true,
            drop_command: "chest.put".to_string(),
            record_owner: town_chest_key(&character("Ada").account).owner,
            record_part: TOWN_CHEST_RECORD_PART.to_string(),
        },
        PlayerId(0),
        None,
    );
    let kept = give_sword(&mut app, 0, "Ada");
    move_item(app.world_mut(), PlayerId(0), kept, &chest, 0, 0, false).unwrap();
    for _ in 0..150 {
        tick(&mut app);
    }
    let back = placed_item(app.world_mut(), sword).expect("the sword is in the world again");
    assert_eq!(back.place.container, chest);
    assert_eq!(
        (back.place.x, back.place.y),
        (0, 3),
        "below the kept sword (3 tall)"
    );
    assert_eq!(chest_of(&app, "Ada").len(), 2, "saved");
}

#[test]
fn two_buyers_on_two_servers_one_gets_it() {
    let shared = SharedMemoryRecordBackend::default();
    let mut first = app_on(on(&shared));
    let mut second = app_on(on(&shared));
    start(&mut first, 0, "Ada", 3);
    let sword = give_sword(&mut first, 0, "Ada");
    send(&mut first, 0, "market.open");
    send(&mut first, 0, &format!("market.list {} 30", sword.0));
    let bob = start(&mut first, 1, "Bob", 100);
    let cid = start(&mut second, 1, "Cid", 100);
    send(&mut first, 1, "market.open");
    send(&mut second, 1, "market.open");
    let bob_copy = window(&mut first, "Bob")[0].0;
    let cid_copy = window(&mut second, "Cid")[0].0;
    drag_into_bag(&mut first, 1, "Bob", bob_copy);
    drag_into_bag(&mut second, 1, "Cid", cid_copy);
    assert_eq!(notice(&first, bob), "");
    assert_eq!(notice(&second, cid), "someone else bought that");
    assert_eq!(
        bases_in_bag(&mut second, "Cid"),
        vec![("gold".to_string(), 100)]
    );
    assert_eq!(balance_of(&first, "Ada"), Some(30));
}

#[test]
fn listings_and_the_market_clock_survive_a_restart() {
    let shared = SharedMemoryRecordBackend::default();
    let mut before = app_on(on(&shared));
    start(&mut before, 0, "Ada", 3);
    let sword = give_sword(&mut before, 0, "Ada");
    send(&mut before, 0, "market.open");
    send(&mut before, 0, &format!("market.list {} 30", sword.0));
    for _ in 0..64 {
        tick(&mut before);
    }
    let saved = before
        .world()
        .resource::<RecordStore>()
        .read(&RecordKey::new("market/dev", CLOCK_PART))
        .unwrap()
        .unwrap();
    assert!(saved.data["seconds"].as_u64().unwrap() >= 1);
    drop(before);
    let mut after = app_on(on(&shared));
    tick(&mut after);
    assert!(
        after.world().resource::<MarketClock>().seconds >= 1.0,
        "the clock went on"
    );
    start(&mut after, 1, "Bob", 100);
    send(&mut after, 1, "market.open");
    assert_eq!(
        window(&mut after, "Bob").len(),
        1,
        "the listing is still offered"
    );
}

/// The sound ids asked for since the last call.
fn heard(app: &mut App) -> Vec<String> {
    std::mem::take(
        &mut app
            .world_mut()
            .resource_mut::<retreat_engine_api::SoundEvents>()
            .requests,
    )
    .into_iter()
    .map(|event| event.id)
    .collect()
}

/// Ada lists a sword; Bob (player 1, this machine's player) is at the market.
fn listed_for_bob(sound: Option<SoundCue>) -> (App, ItemUid, ItemUid) {
    let mut app = app_on(RecordStore::in_memory());
    app.insert_resource(MarketConfig {
        fee_percent: 10,
        listing_seconds: 2.0,
        clock_save_seconds: 0.5,
        refresh_seconds: 0.1,
        purchase_sound: sound,
        ..MarketConfig::default()
    });
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    start(&mut app, 0, "Ada", 20);
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, &format!("market.list {} 50", sword.0));
    start(&mut app, 1, "Bob", 200);
    send(&mut app, 1, "market.open");
    tick(&mut app);
    let copy = window(&mut app, "Bob")[0].0;
    (app, sword, copy)
}

/// Crawler phase 6: a purchase is heard once by its buyer.
#[test]
fn a_market_purchase_is_heard_once_by_the_buyer() {
    let (mut app, sword, copy) = listed_for_bob(Some(SoundCue::new("sounds/purchase.wav", 0.5)));
    assert!(heard(&mut app).is_empty());
    drag_into_bag(&mut app, 1, "Bob", copy);
    tick(&mut app);
    assert_eq!(heard(&mut app), [format!("purchase/{}", sword.0)]);
    for _ in 0..20 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a purchase is heard once");
}

#[test]
fn taking_an_own_listing_back_is_no_purchase() {
    let mut app = app_on(RecordStore::in_memory());
    app.insert_resource(MarketConfig {
        purchase_sound: Some(SoundCue::new("sounds/purchase.wav", 0.5)),
        ..MarketConfig::default()
    });
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    start(&mut app, 0, "Ada", 20);
    let sword = give_sword(&mut app, 0, "Ada");
    send(&mut app, 0, "market.open");
    send(&mut app, 0, &format!("market.list {} 50", sword.0));
    tick(&mut app);
    let copies = window(&mut app, "Ada");
    drag_into_bag(&mut app, 0, "Ada", copies[0].0);
    tick(&mut app);
    assert_eq!(
        bases_in_bag(&mut app, "Ada"),
        vec![("gold".to_string(), 17), ("short_sword".to_string(), 1)]
    );
    assert!(heard(&mut app).is_empty());
}

#[test]
fn a_market_purchase_is_silent_by_default() {
    let (mut app, _, copy) = listed_for_bob(None);
    drag_into_bag(&mut app, 1, "Bob", copy);
    tick(&mut app);
    assert_eq!(
        bases_in_bag(&mut app, "Bob"),
        vec![("gold".to_string(), 150), ("short_sword".to_string(), 1)]
    );
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid MarketConfig: purchase_sound")]
fn a_too_loud_purchase_names_its_field() {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(MarketConfig {
            purchase_sound: Some(SoundCue::new("sounds/purchase.wav", 99.0)),
            ..MarketConfig::default()
        })
        .add_plugins(MarketModulePlugin);
}
