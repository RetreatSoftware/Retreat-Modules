//! Corpses with only Bevy and the contract crates: a death moves everything carried and worn into
//! the corpse's record in one write, the corpse lies where the body fell, ages away with what is
//! left in it, and comes back after a restart.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetPose, RecordKey, RecordStore, RemoveNetEntity, RetiredEntity,
    SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_corpse_loot::*;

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

fn make_app(store: RecordStore) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(store)
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(catalog())
        .insert_resource(GameWorld("dev".to_string()))
        .insert_resource(CorpseLootConfig {
            lifetime_seconds: 1.0,
            ..CorpseLootConfig::default()
        })
        .add_plugins(CorpseLootModulePlugin);
    app
}

fn ada() -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId("ada-1".to_string()),
        name: "Ada".to_string(),
        account: AccountId("ada".to_string()),
    }
}

fn container(kind: ContainerKind, part: &str) -> ItemContainer {
    ItemContainer {
        id: container_id(kind, &ada().id),
        kind,
        title: part.to_string(),
        layout: match kind {
            ContainerKind::Equipment => ContainerLayout::Equipment,
            _ => ContainerLayout::Grid {
                columns: 6,
                rows: 6,
                visible_rows: 0,
            },
        },
        character: ada().id,
        only_in_safe_area: false,
        drop_command: String::new(),
        record_owner: character_record_owner(&ada().id),
        record_part: part.to_string(),
    }
}

/// Ada's body at (500, 0.9, 3) with two swords in the bag and one worn; returns the body.
fn ada_with_items(app: &mut App) -> Entity {
    let world = app.world_mut();
    let body = world
        .spawn((
            Name::new("ada"),
            PlayerId(0),
            ada(),
            Transform::from_xyz(500.0, 0.9, 3.0),
        ))
        .id();
    open_container(
        world,
        container(ContainerKind::Bag, "test_bag"),
        PlayerId(0),
    )
    .unwrap();
    open_container(
        world,
        container(ContainerKind::Equipment, "test_equipment"),
        PlayerId(0),
    )
    .unwrap();
    add_to_container(
        world,
        PlayerId(0),
        &container_id(ContainerKind::Bag, &ada().id),
        NewItems {
            unique: vec![sword(), sword()],
            stack: None,
        },
        ExtraRecords::default(),
    )
    .unwrap();
    let uid = allocate_item_uids(world, 1).unwrap()[0];
    apply_item_transaction(
        world,
        PlayerId(0),
        ItemTransaction {
            put: vec![PlacedItem {
                item: GridItem { uid, ..sword() },
                place: ItemPlace {
                    container: container_id(ContainerKind::Equipment, &ada().id),
                    x: EquipSlot::MainHand.index(),
                    y: 0,
                    rotated: false,
                },
            }],
            ..Default::default()
        },
    )
    .unwrap();
    body
}

fn die(app: &mut App, body: Entity, faction: CombatFaction) {
    let position = app.world().get::<Transform>(body).unwrap().translation;
    app.world_mut().write_message(CombatantDied {
        victim: body,
        faction,
        killer: None,
        position,
    });
    app.world_mut().run_schedule(FixedUpdate);
}

fn record_items(app: &App, key: &RecordKey) -> Option<usize> {
    let record = app.world().resource::<RecordStore>().read(key).unwrap()?;
    Some(record.data["items"].as_array().unwrap().len())
}

fn corpses(app: &mut App) -> Vec<(Entity, LootPile, Vec3, LootPileRecord, usize)> {
    let world = app.world_mut();
    world
        .query_filtered::<(
            Entity,
            &LootPile,
            &NetPose,
            &LootPileRecord,
            &LootPileContents,
        ), (Without<RetiredEntity>, Without<RemoveNetEntity>)>()
        .iter(world)
        .map(|(entity, pile, pose, record, contents)| {
            (
                entity,
                pile.clone(),
                pose.translation,
                record.clone(),
                contents.0.len(),
            )
        })
        .collect()
}

#[test]
fn a_death_moves_everything_carried_and_worn_into_a_corpse_in_one_write() {
    let mut app = make_app(RecordStore::in_memory());
    let body = ada_with_items(&mut app);
    let bag = RecordKey::new("character/ada-1", "test_bag");
    let equipment = RecordKey::new("character/ada-1", "test_equipment");
    assert_eq!(record_items(&app, &bag), Some(2));
    assert_eq!(record_items(&app, &equipment), Some(1));
    die(&mut app, body, CombatFaction::Player);
    assert_eq!(record_items(&app, &bag), Some(0), "the bag is empty");
    assert_eq!(record_items(&app, &equipment), Some(0), "nothing is worn");
    let found = corpses(&mut app);
    assert_eq!(found.len(), 1);
    let (_, pile, at, record, count) = &found[0];
    assert_eq!(pile.title, "Ada's corpse");
    assert_eq!(pile.look, LootLook::Corpse);
    assert_eq!(*count, 3);
    assert_eq!(*at, Vec3::new(500.0, 0.0, 3.0), "where the body fell");
    assert_eq!(record.0.owner, "corpses/dev");
    assert_eq!(
        record_items(&app, &record.0),
        Some(3),
        "the corpse's record"
    );
    // The items left the character's containers.
    let world = app.world_mut();
    assert!(container_items(world, &container_id(ContainerKind::Bag, &ada().id)).is_empty());
    run_command_line(app.world_mut(), "assert.corpses 1").unwrap();
}

#[test]
fn a_monster_death_leaves_no_corpse() {
    let mut app = make_app(RecordStore::in_memory());
    let body = ada_with_items(&mut app);
    die(&mut app, body, CombatFaction::Monster);
    assert!(corpses(&mut app).is_empty());
}

#[test]
fn when_its_time_is_over_the_corpse_and_what_is_left_are_gone() {
    let mut app = make_app(RecordStore::in_memory());
    let body = ada_with_items(&mut app);
    die(&mut app, body, CombatFaction::Player);
    let key = corpses(&mut app)[0].3.0.clone();
    for _ in 0..70 {
        app.world_mut().run_schedule(FixedUpdate);
    }
    assert!(corpses(&mut app).is_empty());
    assert_eq!(record_items(&app, &key), None, "its record is deleted");
    let info = RecordKey::new(key.owner.clone(), format!("{}-info", key.part));
    assert!(
        app.world()
            .resource::<RecordStore>()
            .read(&info)
            .unwrap()
            .is_none()
    );
}

#[test]
fn corpses_come_back_after_a_restart() {
    let mut app = make_app(RecordStore::in_memory());
    let body = ada_with_items(&mut app);
    die(&mut app, body, CombatFaction::Player);
    let store = app.world_mut().remove_resource::<RecordStore>().unwrap();
    let mut again = make_app(store);
    again.world_mut().run_schedule(FixedUpdate);
    let found = corpses(&mut again);
    assert_eq!(found.len(), 1);
    assert_eq!(found[0].1.title, "Ada's corpse");
    assert_eq!(found[0].4, 3);
    assert_eq!(found[0].2, Vec3::new(500.0, 0.0, 3.0));
    // Another world's server does not bring it back.
    let store = again.world_mut().remove_resource::<RecordStore>().unwrap();
    let mut other = make_app(store);
    other.insert_resource(GameWorld("two".to_string()));
    other.world_mut().run_schedule(FixedUpdate);
    assert!(corpses(&mut other).is_empty());
}

#[test]
fn a_reset_dungeon_ends_its_corpses_at_once_with_their_records() {
    let mut app = make_app(RecordStore::in_memory());
    app.world_mut().insert_resource(MapAreas(vec![Area {
        id: AreaId("dungeon".to_string()),
        name: "Dungeon".to_string(),
        rules: AreaRules {
            safe: false,
            pvp: true,
            tier: 1,
            max_entry_level: None,
        },
        min: Vec2::new(450.0, -50.0),
        max: Vec2::new(550.0, 50.0),
        home: false,
    }]));
    let body = ada_with_items(&mut app);
    die(&mut app, body, CombatFaction::Player);
    let key = corpses(&mut app)[0].3.0.clone();
    app.world_mut().write_message(DungeonReset {
        area: AreaId("elsewhere".to_string()),
    });
    app.world_mut().run_schedule(FixedUpdate);
    assert_eq!(
        corpses(&mut app).len(),
        1,
        "another area's reset changes nothing"
    );
    app.world_mut().write_message(DungeonReset {
        area: AreaId("dungeon".to_string()),
    });
    app.world_mut().run_schedule(FixedUpdate);
    assert!(corpses(&mut app).is_empty());
    assert_eq!(record_items(&app, &key), None, "its record is deleted");
}
