//! Direct trade with only Bevy and the contract crates: the trade rules (pure) and the module on a
//! server: requests in the city only and near each other, offers as ordinary item moves, the partner's private copies,
//! a change taking confirmations back, the swap in one saved write (gold included), a swap that
//! does not fit, and cancelling or leaving returning the offer. Hand-made bags stand in for the bag
//! module.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetCommandSender, NetPrivateTo, RecordKey, RecordStore, RemoveNetEntity,
    SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_direct_trade::*;

fn id(name: &str) -> CharacterId {
    CharacterId(name.to_string())
}

// ---- Pure rules ----

#[test]
fn an_accepted_request_opens_a_trade_and_both_must_confirm() {
    let mut book = TradeBook::default();
    book.request(&id("ada-1"), &id("bob-1"), 100).unwrap();
    assert_eq!(book.request_for(&id("bob-1")).unwrap().from, id("ada-1"));
    book.accept(&id("bob-1")).unwrap();
    let trade = book.trade_of(&id("ada-1")).unwrap().clone();
    assert_eq!(trade.partner_of(&id("bob-1")), Some(&id("ada-1")));
    book.confirm(&id("ada-1")).unwrap();
    assert!(!book.trade_of(&id("ada-1")).unwrap().both_confirmed());
    book.confirm(&id("bob-1")).unwrap();
    assert!(book.trade_of(&id("ada-1")).unwrap().both_confirmed());
}

#[test]
fn a_changed_offer_takes_both_confirmations_back() {
    let mut book = TradeBook::default();
    book.request(&id("ada-1"), &id("bob-1"), 100).unwrap();
    book.accept(&id("bob-1")).unwrap();
    book.see_offers(&id("ada-1"), vec![(1, 1)], Vec::new());
    book.confirm(&id("ada-1")).unwrap();
    book.confirm(&id("bob-1")).unwrap();
    book.see_offers(&id("bob-1"), Vec::new(), vec![(1, 1)]);
    assert!(
        book.trade_of(&id("ada-1")).unwrap().both_confirmed(),
        "nothing changed"
    );
    book.see_offers(&id("bob-1"), vec![(2, 50)], vec![(1, 1)]);
    let trade = book.trade_of(&id("ada-1")).unwrap();
    assert!(!trade.a_confirmed && !trade.b_confirmed);
}

#[test]
fn requests_refuse_oneself_and_busy_traders_and_expire() {
    let mut book = TradeBook::default();
    assert_eq!(
        book.request(&id("ada-1"), &id("ada-1"), 10),
        Err("you cannot trade with yourself".to_string())
    );
    book.request(&id("ada-1"), &id("bob-1"), 10).unwrap();
    book.accept(&id("bob-1")).unwrap();
    assert_eq!(
        book.request(&id("cid-1"), &id("ada-1"), 10),
        Err("they are already trading".to_string())
    );
    book.request(&id("cid-1"), &id("dee-1"), 1).unwrap();
    book.tick();
    assert_eq!(
        book.accept(&id("dee-1")),
        Err("nobody asked you to trade".to_string())
    );
    assert_eq!(
        book.keep_only(&[id("ada-1")]),
        vec![id("ada-1"), id("bob-1")]
    );
    assert!(book.trades.is_empty());
}

// ---- The module ----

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
            base("greatsword", UVec2::new(1, 4), 1),
            base("cap", UVec2::new(2, 2), 1),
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

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(RecordStore::in_memory())
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(catalog())
        .add_plugins(DirectTradeModulePlugin);
    // A city (safe) around the origin and a dungeon to the east.
    let area = |name: &str, min: Vec2, max: Vec2, safe: bool, home: bool| Area {
        id: AreaId(name.to_string()),
        name: name.to_string(),
        min,
        max,
        rules: AreaRules {
            safe,
            pvp: !safe,
            tier: 0,
            max_entry_level: None,
        },
        home,
    };
    app.world_mut().insert_resource(MapAreas(vec![
        area("city", Vec2::splat(-40.0), Vec2::splat(40.0), true, true),
        area(
            "dungeon",
            Vec2::new(400.0, -40.0),
            Vec2::new(600.0, 40.0),
            false,
            false,
        ),
    ]));
    app
}

fn character(name: &str) -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId(format!("{}-1", name.to_lowercase())),
        name: name.to_string(),
        account: AccountId(name.to_lowercase()),
    }
}

fn bag_of(name: &str) -> ContainerId {
    container_id(ContainerKind::Bag, &character(name).id)
}

/// `name` playing as `player` in the city with a hand-made `columns` x 4 bag.
fn start(app: &mut App, player: u32, name: &str, columns: u32) -> Entity {
    let playing = character(name);
    let body = app
        .world_mut()
        .spawn((
            Name::new(format!("character_{}_1", playing.id.0)),
            PlayerId(player),
            playing.clone(),
            Transform::from_xyz(f32::from(player as u8), 0.6, 0.0),
            InArea(AreaId("city".to_string())),
        ))
        .id();
    spawn_container(
        app.world_mut(),
        ItemContainer {
            id: bag_of(name),
            kind: ContainerKind::Bag,
            title: "Bag".to_string(),
            layout: ContainerLayout::Grid {
                columns,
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
        None,
    );
    tick(app);
    body
}

fn give(app: &mut App, player: u32, name: &str, base: &str, size: UVec2) -> ItemUid {
    add_to_container(
        app.world_mut(),
        PlayerId(player),
        &bag_of(name),
        NewItems {
            unique: vec![GridItem {
                uid: ItemUid(0),
                base: base.to_string(),
                rarity: "common".to_string(),
                affixes: Vec::new(),
                level_requirement: 1,
                quantity: 1,
                size,
            }],
            stack: None,
        },
        ExtraRecords::default(),
    )
    .unwrap()[0]
}

fn give_gold(app: &mut App, player: u32, name: &str, amount: u32) -> ItemUid {
    add_to_container(
        app.world_mut(),
        PlayerId(player),
        &bag_of(name),
        NewItems {
            unique: Vec::new(),
            stack: Some(("gold".to_string(), amount)),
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

fn state(app: &mut App, name: &str) -> TradeState {
    let world = app.world_mut();
    let entity = named_entity(world, &trade_state_name(&character(name).id)).unwrap();
    world.get::<TradeState>(entity).unwrap().clone()
}

fn bases(app: &mut App, container: &ContainerId) -> Vec<(String, u32)> {
    let mut found: Vec<(String, u32)> = container_items(app.world_mut(), container)
        .into_iter()
        .map(|placed| (placed.item.base, placed.item.quantity))
        .collect();
    found.sort();
    found
}

fn offer_of(name: &str) -> ContainerId {
    container_id(ContainerKind::TradeOffer, &character(name).id)
}

fn view_of(name: &str) -> ContainerId {
    container_id(ContainerKind::TradeView, &character(name).id)
}

/// Ada and Bob trading: Ada offers a greatsword, Bob 150 gold.
fn trading() -> (App, ItemUid, ItemUid) {
    let mut app = app();
    start(&mut app, 0, "Ada", 4);
    start(&mut app, 1, "Bob", 4);
    let sword = give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    let gold = give_gold(&mut app, 1, "Bob", 150);
    send(&mut app, 0, "trade.request bob");
    assert_eq!(state(&mut app, "Bob").requested_by, "Ada");
    send(&mut app, 1, "trade.accept");
    assert_eq!(state(&mut app, "Ada").partner, "Bob");
    assert_eq!(state(&mut app, "Bob").partner, "Ada");
    send(&mut app, 0, &format!("trade.put {} 0 0 0", sword.0));
    send(&mut app, 1, &format!("trade.put {} 0 0 0", gold.0));
    (app, sword, gold)
}

#[test]
fn both_confirm_and_everything_changes_hands_in_one_saved_write() {
    let (mut app, sword, gold) = trading();
    assert_eq!(
        bases(&mut app, &offer_of("Ada")),
        vec![("greatsword".to_string(), 1)]
    );
    // Bob sees a copy of Ada's offer, sent only to him.
    assert_eq!(
        bases(&mut app, &view_of("Bob")),
        vec![("greatsword".to_string(), 1)]
    );
    let copy = container_items(app.world_mut(), &view_of("Bob"))[0]
        .item
        .uid;
    assert!(copy.0 >= DISPLAY_UID_BASE);
    let copy_entity = named_entity(app.world_mut(), &item_entity_name(copy)).unwrap();
    assert_eq!(
        app.world()
            .get::<NetPrivateTo>(copy_entity)
            .unwrap()
            .client_id,
        1
    );
    send(&mut app, 0, "trade.confirm");
    assert!(state(&mut app, "Bob").they_confirmed);
    send(&mut app, 1, "trade.confirm");
    assert_eq!(state(&mut app, "Ada").partner, "", "the trade is over");
    assert_eq!(
        bases(&mut app, &bag_of("Ada")),
        vec![("gold".to_string(), 150)]
    );
    assert_eq!(
        bases(&mut app, &bag_of("Bob")),
        vec![("greatsword".to_string(), 1)]
    );
    assert!(container_items(app.world_mut(), &offer_of("Ada")).is_empty());
    assert!(container_items(app.world_mut(), &view_of("Bob")).is_empty());
    // The same items (uids), now private to their new owners, and saved so.
    let bobs = placed_item(app.world_mut(), sword).unwrap();
    assert_eq!(bobs.place.container, bag_of("Bob"));
    let entity = named_entity(app.world_mut(), &item_entity_name(sword)).unwrap();
    assert_eq!(
        app.world().get::<NetPrivateTo>(entity).unwrap().client_id,
        1
    );
    assert_eq!(
        placed_item(app.world_mut(), gold).unwrap().place.container,
        bag_of("Ada")
    );
    let store = app.world().resource::<RecordStore>();
    let saved = |owner: &str, part: &str| {
        store
            .read(&RecordKey::new(owner, part))
            .unwrap()
            .unwrap()
            .data["items"]
            .as_array()
            .unwrap()
            .len()
    };
    assert_eq!(saved("character/ada-1", "bag"), 1);
    assert_eq!(saved("character/bob-1", "bag"), 1);
    assert_eq!(saved("character/ada-1", TRADE_RECORD_PART), 0);
    assert_eq!(saved("character/bob-1", TRADE_RECORD_PART), 0);
}

#[test]
fn changing_an_offer_takes_both_confirmations_back() {
    let (mut app, sword, _) = trading();
    send(&mut app, 0, "trade.confirm");
    send(&mut app, 1, "trade.cancel");
    assert_eq!(state(&mut app, "Ada").notice, "Bob cancelled the trade");
    // The offers went back into the bags.
    assert_eq!(
        bases(&mut app, &bag_of("Ada")),
        vec![("greatsword".to_string(), 1)]
    );
    assert_eq!(
        bases(&mut app, &bag_of("Bob")),
        vec![("gold".to_string(), 150)]
    );
    let (mut app, sword_again, _) = trading();
    let _ = sword;
    send(&mut app, 0, "trade.confirm");
    let cap = give(&mut app, 0, "Ada", "cap", UVec2::new(2, 2));
    send(&mut app, 0, &format!("trade.put {} 2 0 0", cap.0));
    assert!(
        !state(&mut app, "Ada").you_confirmed,
        "her change took it back"
    );
    send(&mut app, 1, "trade.confirm");
    assert!(state(&mut app, "Ada").they_confirmed);
    assert_eq!(
        bases(&mut app, &bag_of("Bob")).len(),
        0,
        "no swap with one confirmation"
    );
    let _ = sword_again;
}

#[test]
fn a_swap_that_does_not_fit_moves_nothing() {
    let mut app = app();
    start(&mut app, 0, "Ada", 4);
    start(&mut app, 1, "Bob", 1);
    let sword = give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    give(&mut app, 1, "Bob", "greatsword", UVec2::new(1, 4));
    send(&mut app, 0, "trade.request Bob");
    send(&mut app, 1, "trade.accept");
    send(&mut app, 0, &format!("trade.put {} 0 0 0", sword.0));
    send(&mut app, 0, "trade.confirm");
    send(&mut app, 1, "trade.confirm");
    assert_eq!(
        state(&mut app, "Ada").notice,
        "Bob's bag has no room for Ada's offer"
    );
    assert_eq!(
        bases(&mut app, &offer_of("Ada")),
        vec![("greatsword".to_string(), 1)]
    );
    assert!(!state(&mut app, "Ada").you_confirmed);
    assert_eq!(state(&mut app, "Ada").partner, "Bob", "still trading");
}

#[test]
fn trading_is_only_in_the_city_and_leaving_it_ends_the_trade() {
    let (mut app, _, _) = trading();
    let ada = named_entity(app.world_mut(), "character_ada-1_1").unwrap();
    app.world_mut()
        .entity_mut(ada)
        .insert(InArea(AreaId("dungeon".to_string())));
    tick(&mut app);
    assert_eq!(state(&mut app, "Bob").partner, "");
    assert_eq!(state(&mut app, "Bob").notice, "the trade ended");
    // Ada is outside the city: her offer cannot move there; Bob's came back.
    assert_eq!(
        bases(&mut app, &bag_of("Bob")),
        vec![("gold".to_string(), 150)]
    );
    send(&mut app, 0, "trade.request Bob");
    assert_eq!(state(&mut app, "Ada").notice, "trade in the city");
    send(&mut app, 1, "trade.request Ada");
    assert_eq!(state(&mut app, "Bob").notice, "Ada is not in the city");
}

#[test]
fn traders_must_stand_near_each_other_and_walking_apart_ends_the_trade() {
    let mut app = app();
    let ada = start(&mut app, 0, "Ada", 4);
    start(&mut app, 1, "Bob", 4);
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(-6.0, 0.6, 0.0));
    send(&mut app, 0, "trade.request Bob");
    assert_eq!(state(&mut app, "Ada").notice, "walk up to Bob to trade");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(-3.0, 0.6, 0.0));
    send(&mut app, 0, "trade.request Bob");
    assert_eq!(state(&mut app, "Bob").requested_by, "Ada");
    // Ada steps away before Bob accepts: refused.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(-8.0, 0.6, 0.0));
    send(&mut app, 1, "trade.accept");
    assert_eq!(state(&mut app, "Bob").notice, "walk up to them to trade");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(-3.0, 0.6, 0.0));
    send(&mut app, 0, "trade.request Bob");
    send(&mut app, 1, "trade.accept");
    assert_eq!(state(&mut app, "Ada").partner, "Bob");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(-10.0, 0.6, 0.0));
    tick(&mut app);
    assert_eq!(state(&mut app, "Ada").partner, "");
    assert_eq!(
        state(&mut app, "Bob").notice,
        "the trade ended: too far apart"
    );
}

#[test]
fn offering_needs_a_trade() {
    let mut app = app();
    start(&mut app, 0, "Ada", 4);
    let sword = give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    send(&mut app, 0, &format!("trade.put {} 0 0 0", sword.0));
    assert_eq!(state(&mut app, "Ada").notice, "start a trade first");
    assert_eq!(
        bases(&mut app, &bag_of("Ada")),
        vec![("greatsword".to_string(), 1)]
    );
}

#[test]
fn the_hud_line_says_who_confirmed() {
    let line = trade_line(&TradeState {
        character: id("ada-1"),
        requested_by: String::new(),
        partner: "Bob".to_string(),
        you_confirmed: true,
        they_confirmed: false,
        notice: String::new(),
        notice_serial: 0,
        trades_done: 0,
    });
    assert_eq!(
        line,
        "Trading with Bob: you confirmed, Bob has not confirmed"
    );
}

#[test]
fn a_confirmation_for_an_offer_that_changed_on_the_way_is_refused() {
    let (mut app, _, _) = trading();
    let lines = |base: &str, quantity: u32| vec![(base.to_string(), quantity, 0, 0)];
    let seen = offer_signature(&lines("gold", 150));
    assert_eq!(
        seen,
        offer_signature(&lines("gold", 150)),
        "the same offer, the same signature"
    );
    assert_ne!(seen, offer_signature(&lines("gold", 100)));
    // Ada confirms what she saw of Bob's offer: 150 gold at (0, 0).
    send(&mut app, 0, &format!("trade.confirm {seen}"));
    assert!(state(&mut app, "Ada").you_confirmed);
    send(&mut app, 0, "trade.cancel");
    let (mut app, _, _) = trading();
    let stale = offer_signature(&lines("gold", 100));
    send(&mut app, 0, &format!("trade.confirm {stale}"));
    assert!(!state(&mut app, "Ada").you_confirmed);
    assert_eq!(
        state(&mut app, "Ada").notice,
        "the offer changed; look again before confirming"
    );
}

#[test]
fn an_offer_that_does_not_fit_back_into_the_bag_goes_to_the_town_chest() {
    let (mut app, sword, _) = trading();
    // Ada's bag fills up while the sword is offered, then the trade ends.
    give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    give(&mut app, 0, "Ada", "greatsword", UVec2::new(1, 4));
    send(&mut app, 0, "trade.cancel");
    assert!(container_items(app.world_mut(), &offer_of("Ada")).is_empty());
    assert!(
        placed_item(app.world_mut(), sword).is_none(),
        "it left the world here"
    );
    let chest = app
        .world()
        .resource::<RecordStore>()
        .read(&town_chest_key(&character("Ada").account))
        .unwrap()
        .expect("the account's chest record");
    assert_eq!(chest.data["items"][0]["uid"], sword.0);
    let offer = app
        .world()
        .resource::<RecordStore>()
        .read(&RecordKey::new("character/ada-1", TRADE_RECORD_PART))
        .unwrap()
        .unwrap();
    assert_eq!(
        offer.data["items"].as_array().unwrap().len(),
        0,
        "the offer was saved empty in the same write"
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

/// Crawler phase 6: Bob (player 1) plays on this machine and hears the swap once.
#[test]
fn a_finished_trade_is_heard_once_by_the_player_here() {
    let (mut app, _, _) = trading();
    app.insert_resource(DirectTradeConfig {
        done_sound: Some(SoundCue::new("sounds/trade_done.wav", 0.5)),
        ..DirectTradeConfig::default()
    });
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    tick(&mut app);
    send(&mut app, 0, "trade.confirm");
    assert!(heard(&mut app).is_empty(), "not before both confirmed");
    send(&mut app, 1, "trade.confirm");
    assert_eq!(heard(&mut app), ["trade/bob-1/1"]);
    assert_eq!(state(&mut app, "Ada").trades_done, 1);
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a trade is heard once");
}

#[test]
fn a_finished_trade_is_silent_by_default() {
    let (mut app, _, _) = trading();
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    tick(&mut app);
    send(&mut app, 0, "trade.confirm");
    send(&mut app, 1, "trade.confirm");
    assert_eq!(state(&mut app, "Bob").trades_done, 1);
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid DirectTradeConfig: done_sound")]
fn a_too_loud_trade_names_its_field() {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(DirectTradeConfig {
            done_sound: Some(SoundCue::new("sounds/trade_done.wav", 99.0)),
            ..DirectTradeConfig::default()
        })
        .add_plugins(DirectTradeModulePlugin);
}

/// A second trade after Bob logged out and in again is heard too (his new state counts from 0).
#[test]
fn a_trade_after_a_logout_and_login_is_heard_again() {
    let (mut app, _, _) = trading();
    app.insert_resource(DirectTradeConfig {
        done_sound: Some(SoundCue::new("sounds/trade_done.wav", 0.5)),
        ..DirectTradeConfig::default()
    });
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    tick(&mut app);
    send(&mut app, 0, "trade.confirm");
    send(&mut app, 1, "trade.confirm");
    assert_eq!(heard(&mut app), ["trade/bob-1/1"]);
    // Bob logs out and in again.
    let body = app
        .world_mut()
        .query_filtered::<(Entity, &PlayerId), With<PlayingCharacter>>()
        .iter(app.world())
        .find(|(_, player)| player.0 == 1)
        .map(|(entity, _)| entity)
        .unwrap();
    let (name, character) = {
        let world = app.world();
        (
            world.get::<Name>(body).unwrap().clone(),
            world.get::<PlayingCharacter>(body).unwrap().clone(),
        )
    };
    let transform = *app.world().get::<Transform>(body).unwrap();
    app.world_mut().entity_mut(body).despawn();
    tick(&mut app);
    tick(&mut app);
    app.world_mut().spawn((
        name,
        PlayerId(1),
        character,
        transform,
        InArea(AreaId("city".to_string())),
    ));
    tick(&mut app);
    tick(&mut app);
    assert_eq!(state(&mut app, "Bob").trades_done, 0, "a new session");
    let gold = give_gold(&mut app, 1, "Bob", 10);
    send(&mut app, 0, "trade.request bob");
    send(&mut app, 1, "trade.accept");
    send(&mut app, 1, &format!("trade.put {} 0 0 0", gold.0));
    send(&mut app, 0, "trade.confirm");
    send(&mut app, 1, "trade.confirm");
    assert_eq!(state(&mut app, "Bob").trades_done, 1);
    assert_eq!(heard(&mut app), ["trade/bob-1/1"]);
}
