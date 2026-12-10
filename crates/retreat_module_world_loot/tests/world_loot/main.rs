//! World loot with only Bevy and the contract crates: opening a pile in reach, taking an item into
//! a hand-made bag, the pile following the window, closing by walking away, one looter at a time.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, CommandResult, RecordStore, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_world_loot::*;

fn catalog() -> GridItemCatalog {
    GridItemCatalog {
        bases: vec![ItemBase {
            id: "sword".to_string(),
            name: "Sword".to_string(),
            size: UVec2::new(1, 3),
            max_stack: 1,
            rollable: true,
            ..Default::default()
        }],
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
        id: CharacterId(format!("{name}-1")),
        name: name.to_string(),
        account: AccountId(name.to_string()),
    }
}

fn sword() -> GridItem {
    GridItem {
        uid: ItemUid(0),
        base: "sword".to_string(),
        rarity: "common".to_string(),
        affixes: Vec::new(),
        level_requirement: 1,
        quantity: 1,
        size: UVec2::new(1, 3),
    }
}

/// One area around everything, safe or not.
fn areas(safe: bool) -> MapAreas {
    MapAreas(vec![Area {
        id: AreaId("world".to_string()),
        name: "World".to_string(),
        rules: AreaRules {
            safe,
            pvp: !safe,
            tier: u32::from(!safe),
            max_entry_level: None,
        },
        min: Vec2::splat(-1000.0),
        max: Vec2::splat(1000.0),
        home: safe,
    }])
}

/// The old tests open piles in a safe area, where they open at the press.
fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(RecordStore::in_memory())
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(catalog())
        .add_plugins(WorldLootModulePlugin);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app.insert_resource(areas(true));
    app
}

/// A body of `name` for player `id` standing at `x` (its middle 0.9 above the feet), with a 6 x 6
/// bag.
fn body(app: &mut App, name: &str, id: u32, x: f32) -> Entity {
    let playing = character(name);
    let body = app
        .world_mut()
        .spawn((
            Name::new(name.to_string()),
            PlayerId(id),
            playing.clone(),
            Transform::from_xyz(x, 0.9, 0.0),
        ))
        .id();
    spawn_container(
        app.world_mut(),
        ItemContainer {
            id: container_id(ContainerKind::Bag, &playing.id),
            kind: ContainerKind::Bag,
            title: "Bag".to_string(),
            layout: ContainerLayout::Grid {
                columns: 6,
                rows: 6,
                visible_rows: 0,
            },
            character: playing.id.clone(),
            only_in_safe_area: false,
            drop_command: "bag.put".to_string(),
            record_owner: character_record_owner(&playing.id),
            record_part: "test_bag".to_string(),
        },
        PlayerId(id),
        None,
    );
    body
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn run(app: &mut App, line: &str) -> CommandResult {
    run_command_line(app.world_mut(), line)
}

fn ok(app: &mut App, line: &str) {
    run(app, line).unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
    tick(app);
}

fn pile(app: &mut App, items: Vec<GridItem>) -> Entity {
    spawn_loot_pile(
        app.world_mut(),
        "rat_1",
        "Rat's loot",
        LootLook::Drop,
        2.0,
        Vec3::new(1.0, 0.0, 0.0),
        items,
    )
}

#[test]
fn a_pile_in_reach_opens_its_items_can_be_taken_and_it_follows() {
    let mut app = app();
    let ada = body(&mut app, "ada", 0, 0.0);
    let heap = pile(&mut app, vec![sword(), sword()]);
    ok(&mut app, "loot.open");
    ok(&mut app, "assert.loot_open");
    let loot = container_id(ContainerKind::Loot, &character("ada").id);
    let items = container_items(app.world_mut(), &loot);
    assert_eq!(items.len(), 2);
    assert!(
        items.iter().all(|placed| placed.item.uid.0 > 0),
        "uids given"
    );
    assert_eq!(
        app.world().get::<LootPile>(heap).unwrap().opened_by,
        Some(character("ada").id)
    );
    let bag = container_id(ContainerKind::Bag, &character("ada").id);
    move_item(
        app.world_mut(),
        PlayerId(0),
        items[0].item.uid,
        &bag,
        0,
        0,
        false,
    )
    .unwrap();
    tick(&mut app);
    ok(&mut app, "assert.loot_items rat_1 1");
    assert_eq!(container_items(app.world_mut(), &bag).len(), 1);
    // Walking away closes it; the rest stays in the pile.
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(20.0, 0.9, 0.0));
    tick(&mut app);
    ok(&mut app, "assert.loot_closed");
    assert_eq!(app.world().get::<LootPile>(heap).unwrap().opened_by, None);
    let left = &app.world().get::<LootPileContents>(heap).unwrap().0;
    assert_eq!(left.len(), 1);
    assert_eq!(
        left[0].uid, items[1].item.uid,
        "the same item, the same uid"
    );
}

#[test]
fn nothing_in_reach_or_someone_else_looting_is_a_notice() {
    let mut app = app();
    let ada = body(&mut app, "ada", 0, 10.0);
    pile(&mut app, vec![sword()]);
    ok(&mut app, "loot.open");
    ok(&mut app, "assert.loot_closed");
    assert!(app.world().get::<ItemNotice>(ada).is_some());
    // Bob opens it first; Ada, now near, is told someone else is looting it.
    body(&mut app, "bob", 1, 0.5);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    ok(&mut app, "loot.open");
    ok(&mut app, "assert.loot_open");
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(1.5, 0.9, 0.0));
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    ok(&mut app, "loot.open");
    ok(&mut app, "assert.loot_closed");
    let notice = app.world().get::<ItemNotice>(ada).unwrap().text.clone();
    assert!(notice.contains("someone else"), "{notice}");
}

/// F is every interaction module's key: pressed with no pile in reach it is another module's press
/// (a portal, a hidden door), so `loot.use` says nothing; in reach it opens as before.
#[test]
fn the_f_key_with_nothing_in_reach_is_silent() {
    let mut app = app();
    let ada = body(&mut app, "ada", 0, 10.0);
    pile(&mut app, vec![sword()]);
    ok(&mut app, "loot.use");
    ok(&mut app, "assert.loot_closed");
    assert!(app.world().get::<ItemNotice>(ada).is_none());
    app.world_mut()
        .entity_mut(ada)
        .insert(Transform::from_xyz(0.5, 0.9, 0.0));
    ok(&mut app, "loot.use");
    for _ in 0..400 {
        tick(&mut app);
    }
    ok(&mut app, "assert.loot_open");
}

#[test]
fn closing_puts_back_what_was_dropped_into_the_window() {
    let mut app = app();
    body(&mut app, "ada", 0, 0.0);
    let heap = pile(&mut app, Vec::new());
    let bag = container_id(ContainerKind::Bag, &character("ada").id);
    let uid = add_to_container(
        app.world_mut(),
        PlayerId(0),
        &bag,
        NewItems {
            unique: vec![sword()],
            stack: None,
        },
        ExtraRecords::default(),
    )
    .unwrap()[0];
    ok(&mut app, "loot.open");
    ok(&mut app, &format!("loot.put {} 0 0 0", uid.0));
    ok(&mut app, "loot.close");
    ok(&mut app, "assert.loot_items rat_1 1");
    assert_eq!(
        app.world().get::<LootPileContents>(heap).unwrap().0[0].uid,
        uid
    );
    assert!(container_items(app.world_mut(), &bag).is_empty());
}

#[test]
fn a_pile_kept_in_a_record_saves_there_so_taking_is_one_write_of_both() {
    use retreat_engine_api::{RecordBatch, RecordKey};
    let mut app = app();
    let ada = body(&mut app, "ada", 0, 0.0);
    let _ = ada;
    // A corpse: its two items already have uids and live in its own record.
    let key = RecordKey::new("corpses/dev", "c900");
    let items: Vec<GridItem> = (0..2)
        .map(|n| GridItem {
            uid: ItemUid(900 + n),
            ..sword()
        })
        .collect();
    let placed: Vec<PlacedItem> = items
        .iter()
        .enumerate()
        .map(|(row, item)| PlacedItem {
            item: item.clone(),
            place: ItemPlace {
                container: ContainerId(String::new()),
                x: 0,
                y: row as u32,
                rotated: false,
            },
        })
        .collect();
    app.world_mut()
        .resource_mut::<RecordStore>()
        .write(RecordBatch::new().put(key.clone(), 1, container_record(&placed)))
        .unwrap();
    let heap = pile(&mut app, items);
    app.world_mut()
        .entity_mut(heap)
        .insert(LootPileRecord(key.clone()));
    ok(&mut app, "loot.open");
    let loot = container_id(ContainerKind::Loot, &character("ada").id);
    assert_eq!(
        container_of(app.world_mut(), &loot).unwrap().record_owner,
        "corpses/dev",
        "the window saves to the corpse's record"
    );
    let bag = container_id(ContainerKind::Bag, &character("ada").id);
    move_item(
        app.world_mut(),
        PlayerId(0),
        ItemUid(900),
        &bag,
        0,
        0,
        false,
    )
    .unwrap();
    tick(&mut app);
    let count = |app: &App, key: &RecordKey| {
        app.world()
            .resource::<RecordStore>()
            .read(key)
            .unwrap()
            .unwrap()
            .data["items"]
            .as_array()
            .unwrap()
            .len()
    };
    assert_eq!(count(&app, &key), 1, "one left in the corpse's record");
    assert_eq!(
        count(&app, &RecordKey::new("character/ada-1", "test_bag")),
        1,
        "and it is in the bag's"
    );
    ok(&mut app, "loot.close");
    assert_eq!(
        app.world().get::<LootPileContents>(heap).unwrap().0.len(),
        1,
        "the pile holds what is left"
    );
    // The looter's own loot record was never written.
    assert!(
        app.world()
            .resource::<RecordStore>()
            .read(&RecordKey::new("character/ada-1", LOOT_RECORD_PART))
            .unwrap()
            .is_none()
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

fn app_with(config: WorldLootConfig) -> App {
    let mut app = App::new();
    app.insert_resource(config);
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(RecordStore::in_memory())
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(catalog())
        .add_plugins(WorldLootModulePlugin);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app.insert_resource(areas(true));
    app
}

/// Opens a pile of two swords and takes the first into the bag; returns the uids.
fn open_and_take_one(app: &mut App) -> Vec<ItemUid> {
    body(app, "ada", 0, 0.0);
    pile(app, vec![sword(), sword()]);
    ok(app, "loot.open");
    tick(app);
    let loot = container_id(ContainerKind::Loot, &character("ada").id);
    let uids: Vec<ItemUid> = container_items(app.world_mut(), &loot)
        .into_iter()
        .map(|placed| placed.item.uid)
        .collect();
    let bag = container_id(ContainerKind::Bag, &character("ada").id);
    move_item(app.world_mut(), PlayerId(0), uids[0], &bag, 0, 0, false).unwrap();
    tick(app);
    uids
}

#[test]
fn an_item_taken_from_a_pile_is_heard_once_and_closing_is_silent() {
    let mut app = app_with(WorldLootConfig {
        take_sound: Some(SoundCue::new("sounds/loot.wav", 0.5)),
        ..WorldLootConfig::default()
    });
    let uids = open_and_take_one(&mut app);
    assert_eq!(heard(&mut app), [format!("loot/{}", uids[0].0)]);
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a take is heard once");
    // Closing takes the rest back into the pile: no take.
    ok(&mut app, "loot.close");
    tick(&mut app);
    ok(&mut app, "assert.loot_closed");
    assert!(heard(&mut app).is_empty());
}

#[test]
fn taking_is_silent_by_default() {
    let mut app = app();
    open_and_take_one(&mut app);
    ok(&mut app, "assert.loot_items rat_1 1");
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid WorldLootConfig: take_sound")]
fn a_too_loud_take_names_its_field() {
    let _ = app_with(WorldLootConfig {
        take_sound: Some(SoundCue::new("sounds/loot.wav", 99.0)),
        ..WorldLootConfig::default()
    });
}

/// The app with a dangerous area, so piles are channeled.
fn dangerous_app() -> App {
    let mut app = app();
    app.insert_resource(areas(false));
    app
}

/// Ticks of the 3 s chest channel at the default 64 ticks a second (1.5 s drop: 96, 4 s corpse: 256).
const CHEST_TICKS: usize = 192;

fn chest(app: &mut App) -> Entity {
    spawn_loot_pile(
        app.world_mut(),
        "chest_1",
        "Chest",
        LootLook::Chest,
        2.0,
        Vec3::new(1.0, 0.0, 0.0),
        vec![sword()],
    )
}

fn channel_of(app: &App, body: Entity) -> Option<Channel> {
    app.world().get::<Channel>(body).copied()
}

#[test]
fn outside_a_safe_area_the_window_opens_only_when_the_channel_completes() {
    let mut app = dangerous_app();
    let ada = body(&mut app, "ada", 0, 0.0);
    chest(&mut app);
    run(&mut app, "loot.open").unwrap();
    let started = channel_of(&app, ada).expect("a channel started");
    assert_eq!(started.action, ChannelAction::OpenLoot);
    assert_eq!(started.total_ticks, CHEST_TICKS as u32);
    for _ in 0..CHEST_TICKS - 1 {
        tick(&mut app);
    }
    run(&mut app, "assert.loot_closed").unwrap();
    tick(&mut app);
    assert!(channel_of(&app, ada).is_none());
    run(&mut app, "assert.loot_open").unwrap();
}

#[test]
fn the_seconds_depend_on_what_the_pile_is_and_zero_opens_at_the_press() {
    let mut app = dangerous_app();
    let ada = body(&mut app, "ada", 0, 0.0);
    pile(&mut app, vec![sword()]);
    run(&mut app, "loot.open").unwrap();
    assert_eq!(channel_of(&app, ada).unwrap().total_ticks, 96, "a drop");
    let mut instant = app_with(WorldLootConfig {
        chest_seconds: 0.0,
        drop_seconds: 0.0,
        ..WorldLootConfig::default()
    });
    instant.insert_resource(areas(false));
    let bob = body(&mut instant, "ada", 0, 0.0);
    chest(&mut instant);
    run(&mut instant, "loot.open").unwrap();
    assert!(channel_of(&instant, bob).is_none());
    run(&mut instant, "assert.loot_open").unwrap();
}

#[test]
fn moving_a_hit_an_attack_pressing_again_or_the_pile_going_cancel_the_channel() {
    type Interruption = (&'static str, fn(&mut App, Entity, Entity));
    let cases: [Interruption; 5] = [
        ("Cancelled: you moved", |app, ada, _| {
            app.world_mut()
                .entity_mut(ada)
                .insert(Transform::from_xyz(0.5, 0.9, 0.0));
        }),
        ("Cancelled: you were hit", |app, ada, _| {
            app.world_mut().write_message(HitApplied {
                target: ada,
                attacker: None,
                amount: 4,
                kind: HitKind::Melee,
                blocked: false,
                remaining: 6,
            });
        }),
        ("Cancelled: you attacked", |app, ada, _| {
            app.world_mut()
                .write_message(AttackStarted { attacker: ada });
        }),
        ("Cancelled", |app, _, _| {
            run(app, "loot.use").unwrap();
        }),
        ("Cancelled: it is gone", |app, _, pile| {
            app.world_mut().entity_mut(pile).despawn();
        }),
    ];
    for (text, interrupt) in cases {
        let mut app = dangerous_app();
        let ada = body(&mut app, "ada", 0, 0.0);
        let pile = chest(&mut app);
        run(&mut app, "loot.open").unwrap();
        for _ in 0..40 {
            tick(&mut app);
        }
        assert!(channel_of(&app, ada).is_some(), "{text}: going");
        interrupt(&mut app, ada, pile);
        tick(&mut app);
        assert!(channel_of(&app, ada).is_none(), "{text}: cancelled");
        assert_eq!(app.world().get::<ChannelNotice>(ada).unwrap().text, text);
        for _ in 0..CHEST_TICKS {
            tick(&mut app);
        }
        run(&mut app, "assert.loot_closed").unwrap();
    }
}
