//! The NPC vendor with only Bevy and the contract crates: prices from item value (pure), the shop
//! window of priced copies at a vendor spot, buying with carried gold first and the account's
//! balance for the rest (one atomic write, saved), selling into the balance, refusals as notices, closing when the
//! character walks away. A hand-made bag stands in for the bag module.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetCommandSender, RecordKey, RecordStore, RemoveNetEntity, SimulationRng,
    run_command_line, serde_json::json,
};
use retreat_gameplay_api::*;
use retreat_module_npc_vendor::*;

fn base(id: &str, size: UVec2, max_stack: u32) -> ItemBase {
    ItemBase {
        id: id.to_string(),
        name: id.to_string(),
        size,
        max_stack,
        rollable: max_stack == 1,
        color: [0.5; 3],
        ..Default::default()
    }
}

fn catalog() -> GridItemCatalog {
    GridItemCatalog {
        bases: vec![
            base("short_sword", UVec2::new(1, 3), 1),
            base("cap", UVec2::new(2, 2), 1),
            base("gold", UVec2::ONE, 1000),
        ],
        rarities: vec![
            ItemRarity {
                id: "common".to_string(),
                name: "Common".to_string(),
                weight: 1,
                affixes: (0, 0),
                color: [1.0; 3],
            },
            ItemRarity {
                id: "rare".to_string(),
                name: "Rare".to_string(),
                weight: 1,
                affixes: (1, 1),
                color: [1.0, 1.0, 0.0],
            },
        ],
        affixes: Vec::new(),
    }
}

fn config() -> NpcVendorConfig {
    NpcVendorConfig {
        stock: vec![StockItem {
            base: "short_sword".to_string(),
            rarity: "common".to_string(),
            level: 1,
        }],
        base_values: vec![("short_sword".to_string(), 40), ("cap".to_string(), 20)],
        rarity_percent: vec![("rare".to_string(), 300)],
        affix_percent: 10,
        buy_percent: 100,
        sell_percent: 50,
        ..NpcVendorConfig::default()
    }
}

fn ada() -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId("ada-1".to_string()),
        name: "Ada".to_string(),
        account: AccountId("ada".to_string()),
    }
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(RecordStore::in_memory())
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(catalog())
        .insert_resource(config())
        .add_plugins(NpcVendorModulePlugin);
    app.world_mut()
        .insert_resource(ServiceSpots(vec![ServiceSpot {
            kind: VENDOR_SPOT_KIND.to_string(),
            position: Vec3::ZERO,
            radius: 2.0,
        }]));
    app
}

fn bag() -> ContainerId {
    container_id(ContainerKind::Bag, &ada().id)
}

/// Ada (player 0) at `x` with a hand-made 4 x 4 bag holding `gold`.
fn start(app: &mut App, x: f32, gold: u32) -> Entity {
    let body = app
        .world_mut()
        .spawn((
            Name::new("character_ada-1_1"),
            PlayerId(0),
            ada(),
            Transform::from_xyz(x, 0.6, 0.0),
        ))
        .id();
    spawn_container(
        app.world_mut(),
        ItemContainer {
            id: bag(),
            kind: ContainerKind::Bag,
            title: "Bag".to_string(),
            layout: ContainerLayout::Grid {
                columns: 4,
                rows: 4,
                visible_rows: 0,
            },
            character: ada().id,
            only_in_safe_area: false,
            drop_command: "bag.put".to_string(),
            record_owner: character_record_owner(&ada().id),
            record_part: "bag".to_string(),
        },
        PlayerId(0),
        None,
    );
    if gold > 0 {
        add_to_container(
            app.world_mut(),
            PlayerId(0),
            &bag(),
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

fn send(app: &mut App, line: &str) {
    app.world_mut().insert_resource(NetCommandSender(Some(0)));
    run_command_line(app.world_mut(), line).unwrap();
    app.world_mut().insert_resource(NetCommandSender(None));
    tick(app);
}

fn notice(app: &App, body: Entity) -> String {
    app.world()
        .get::<ItemNotice>(body)
        .map_or(String::new(), |n| n.text.clone())
}

fn bag_items(app: &mut App) -> Vec<(String, u32)> {
    container_items(app.world_mut(), &bag())
        .into_iter()
        .map(|placed| (placed.item.base, placed.item.quantity))
        .collect()
}

fn saved_balance(app: &App) -> Option<u64> {
    app.world()
        .resource::<RecordStore>()
        .read(&balance_key(&ada().account))
        .unwrap()
        .and_then(|record| record.data.get("balance").and_then(|b| b.as_u64()))
}

/// The display copy of the shop's first offer.
fn first_copy(app: &mut App) -> ItemUid {
    container_items(
        app.world_mut(),
        &container_id(ContainerKind::Vendor, &ada().id),
    )[0]
    .item
    .uid
}

/// Drags shop copy `copy` into the bag at `(x, y)`, as the bag's drop does.
fn drag_into_bag(app: &mut App, copy: ItemUid, x: u32, y: u32) {
    move_item(app.world_mut(), PlayerId(0), copy, &bag(), x, y, false).unwrap();
    tick(app);
}

#[test]
fn prices_come_from_the_item_value() {
    let config = config();
    let item = |base: &str, rarity: &str, affixes: usize, quantity: u32| GridItem {
        uid: ItemUid(1),
        base: base.to_string(),
        rarity: rarity.to_string(),
        affixes: (0..affixes)
            .map(|_| RolledAffix {
                affix: "strength".to_string(),
                value: 1,
            })
            .collect(),
        level_requirement: 1,
        quantity,
        size: UVec2::ONE,
    };
    assert_eq!(
        item_value(&config, &item("short_sword", "common", 0, 1)),
        Some(40)
    );
    assert_eq!(
        item_value(&config, &item("short_sword", "rare", 1, 1)),
        Some(132)
    );
    assert_eq!(item_value(&config, &item("cap", "common", 0, 2)), Some(40));
    assert_eq!(item_value(&config, &item("gold", "common", 0, 50)), None);
    assert_eq!(item_value(&config, &item("boots", "common", 0, 1)), None);
    assert_eq!(
        buy_price(&config, &item("short_sword", "common", 0, 1)),
        Some(40)
    );
    assert_eq!(
        sell_price(&config, &item("short_sword", "common", 0, 1)),
        Some(20)
    );
}

#[test]
fn the_shop_shows_priced_copies_that_are_never_saved() {
    let mut app = app();
    let body = start(&mut app, 0.0, 0);
    send(&mut app, "vendor.open");
    assert_eq!(notice(&app, body), "");
    let copy = first_copy(&mut app);
    assert!(copy.0 >= DISPLAY_UID_BASE, "a display uid");
    run_command_line(app.world_mut(), "assert.vendor_price short_sword 40").unwrap_err();
    // (`assert.vendor_price` is this machine's player's; Ada is player 0 of a solo machine.)
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    run_command_line(app.world_mut(), "assert.vendor_open").unwrap();
    run_command_line(app.world_mut(), "assert.vendor_price short_sword 40").unwrap();
    let store = app.world().resource::<RecordStore>();
    assert!(
        store
            .read(&RecordKey::new("character/ada-1", "npc_vendor"))
            .unwrap()
            .is_none()
    );
}

#[test]
fn buying_with_carried_gold_pays_and_places_in_one_saved_write() {
    let mut app = app();
    let body = start(&mut app, 0.0, 100);
    send(&mut app, "vendor.open");
    let copy = first_copy(&mut app);
    drag_into_bag(&mut app, copy, 3, 0);
    assert_eq!(notice(&app, body), "");
    let mut items = bag_items(&mut app);
    items.sort();
    assert_eq!(
        items,
        vec![("gold".to_string(), 60), ("short_sword".to_string(), 1)]
    );
    let sword = container_items(app.world_mut(), &bag())
        .into_iter()
        .find(|placed| placed.item.base == "short_sword")
        .unwrap();
    assert_eq!(
        (sword.place.x, sword.place.y),
        (3, 0),
        "where it was dropped"
    );
    assert!(sword.item.uid.0 < DISPLAY_UID_BASE, "a real uid");
    let saved = app
        .world()
        .resource::<RecordStore>()
        .read(&RecordKey::new("character/ada-1", "bag"))
        .unwrap()
        .unwrap();
    assert_eq!(
        saved.data["items"].as_array().unwrap().len(),
        2,
        "both saved"
    );
    // The copy is still offered (unlimited stock).
    assert_eq!(first_copy(&mut app), copy);
}

#[test]
fn carried_gold_pays_first_and_the_balance_covers_the_rest() {
    let mut app = app();
    let body = start(&mut app, 0.0, 15);
    app.world_mut()
        .resource_mut::<RecordStore>()
        .put(balance_key(&ada().account), 1, json!({ "balance": 50 }))
        .unwrap();
    send(&mut app, "vendor.open");
    let copy = first_copy(&mut app);
    // 40: the 15 carried, then 25 from the balance, in one write.
    drag_into_bag(&mut app, copy, 1, 0);
    assert_eq!(notice(&app, body), "");
    assert_eq!(saved_balance(&app), Some(25));
    assert_eq!(bag_items(&mut app), vec![("short_sword".to_string(), 1)]);
    // From the balance alone.
    drag_into_bag(&mut app, copy, 2, 0);
    assert_eq!(
        notice(&app, body),
        "that costs 40 gold; you have 0 carried and 25 safe"
    );
    assert_eq!(saved_balance(&app), Some(25), "nothing changed");
    app.world_mut()
        .resource_mut::<RecordStore>()
        .put(balance_key(&ada().account), 1, json!({ "balance": 45 }))
        .unwrap();
    drag_into_bag(&mut app, copy, 2, 0);
    assert_eq!(notice(&app, body), "");
    assert_eq!(saved_balance(&app), Some(5));
}

#[test]
fn too_little_gold_or_room_refuses_and_changes_nothing() {
    let mut app = app();
    let body = start(&mut app, 0.0, 30);
    send(&mut app, "vendor.open");
    let copy = first_copy(&mut app);
    drag_into_bag(&mut app, copy, 0, 0);
    assert_eq!(
        notice(&app, body),
        "that costs 40 gold; you have 30 carried and 0 safe"
    );
    assert_eq!(bag_items(&mut app), vec![("gold".to_string(), 30)]);
    let equipment = container_id(ContainerKind::Equipment, &ada().id);
    move_item(app.world_mut(), PlayerId(0), copy, &equipment, 0, 0, false).ok();
    tick(&mut app);
    // A drop on anything but the bag (here: a container that is not even open) buys nothing.
    assert_eq!(bag_items(&mut app), vec![("gold".to_string(), 30)]);
}

#[test]
fn selling_puts_the_price_into_the_saved_balance() {
    let mut app = app();
    let body = start(&mut app, 0.0, 100);
    add_to_container(
        app.world_mut(),
        PlayerId(0),
        &bag(),
        NewItems {
            unique: vec![GridItem {
                uid: ItemUid(0),
                base: "cap".to_string(),
                rarity: "common".to_string(),
                affixes: Vec::new(),
                level_requirement: 1,
                quantity: 1,
                size: UVec2::new(2, 2),
            }],
            stack: None,
        },
        ExtraRecords::default(),
    )
    .unwrap();
    let cap = container_items(app.world_mut(), &bag())
        .into_iter()
        .find(|placed| placed.item.base == "cap")
        .unwrap()
        .item
        .uid;
    let gold = container_items(app.world_mut(), &bag())
        .into_iter()
        .find(|placed| placed.item.base == "gold")
        .unwrap()
        .item
        .uid;
    send(&mut app, "vendor.open");
    send(&mut app, &format!("vendor.sell {} 0 0 0", cap.0));
    assert_eq!(notice(&app, body), "");
    assert_eq!(saved_balance(&app), Some(10));
    assert_eq!(bag_items(&mut app), vec![("gold".to_string(), 100)]);
    send(&mut app, &format!("vendor.sell {} 0 0 0", gold.0));
    assert_eq!(notice(&app, body), "the vendor does not buy that");
    assert_eq!(saved_balance(&app), Some(10));
}

#[test]
fn the_shop_is_only_at_the_vendor_and_closes_when_walking_away() {
    let mut app = app();
    let body = start(&mut app, 10.0, 0);
    send(&mut app, "vendor.open");
    assert_eq!(notice(&app, body), "walk up to the vendor in the city");
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(0.5, 0.6, 0.0));
    send(&mut app, "vendor.open");
    let shop = container_id(ContainerKind::Vendor, &ada().id);
    assert!(container_entity(app.world_mut(), &shop).is_some());
    app.world_mut()
        .entity_mut(body)
        .insert(Transform::from_xyz(9.0, 0.6, 0.0));
    tick(&mut app);
    assert!(container_entity(app.world_mut(), &shop).is_none(), "closed");
    assert!(
        container_items(app.world_mut(), &shop).is_empty(),
        "its copies went too"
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

/// Crawler phase 6: a purchase is heard once by its buyer; a refused one is silent.
#[test]
fn a_purchase_is_heard_once_by_the_buyer() {
    let mut app = app();
    app.insert_resource(NpcVendorConfig {
        purchase_sound: Some(SoundCue::new("sounds/purchase.wav", 0.5)),
        ..config()
    });
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    start(&mut app, 0.0, 50);
    send(&mut app, "vendor.open");
    tick(&mut app);
    let copy = first_copy(&mut app);
    drag_into_bag(&mut app, copy, 3, 0);
    tick(&mut app);
    let sword = container_items(app.world_mut(), &bag())
        .into_iter()
        .find(|placed| placed.item.base == "short_sword")
        .unwrap();
    assert_eq!(heard(&mut app), [format!("purchase/{}", sword.item.uid.0)]);
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a purchase is heard once");
    // 10 gold left: the next sword is refused, silently.
    let copy = first_copy(&mut app);
    drag_into_bag(&mut app, copy, 3, 1);
    tick(&mut app);
    assert!(heard(&mut app).is_empty());
}

#[test]
fn a_purchase_is_silent_by_default() {
    let mut app = app();
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    start(&mut app, 0.0, 100);
    send(&mut app, "vendor.open");
    tick(&mut app);
    let copy = first_copy(&mut app);
    drag_into_bag(&mut app, copy, 3, 0);
    tick(&mut app);
    assert_eq!(bag_items(&mut app).len(), 2);
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid NpcVendorConfig: purchase_sound")]
fn a_too_loud_purchase_names_its_field() {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(NpcVendorConfig {
            purchase_sound: Some(SoundCue::new("sounds/purchase.wav", 99.0)),
            ..config()
        })
        .add_plugins(NpcVendorModulePlugin);
}
