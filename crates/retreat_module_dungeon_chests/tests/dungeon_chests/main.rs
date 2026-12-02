//! Dungeon chests with only Bevy and the contract crates: placed and filled, experience once per
//! fill and character, a refill some time after the first opening.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, RetiredEntity, SimulationRng, run_command_line};
use retreat_gameplay_api::*;
use retreat_module_dungeon_chests::*;

#[derive(Resource, Default)]
struct Xp(Vec<(Entity, u32)>);

fn collect(mut xp: MessageReader<XpAwarded>, mut seen: ResMut<Xp>) {
    seen.0
        .extend(xp.read().map(|award| (award.body, award.amount)));
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(2))
        .insert_resource(GridItemCatalog {
            bases: vec![ItemBase {
                id: "gold".to_string(),
                name: "Gold".to_string(),
                size: UVec2::ONE,
                max_stack: 100,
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
        })
        .insert_resource(LootTables {
            tables: vec![LootTable {
                id: "chest".to_string(),
                items: (0, 0),
                gold: (150, 150),
                bases: Vec::new(),
            }],
            gold_base: "gold".to_string(),
        })
        .insert_resource(DungeonChestsConfig {
            kinds: vec![ChestKind {
                id: "small".to_string(),
                title: "Chest".to_string(),
                loot_table: "chest".to_string(),
                item_level: 1,
                xp: 60,
                refill_seconds: 1.0,
            }],
            ..Default::default()
        })
        .init_resource::<Xp>()
        .add_plugins(DungeonChestsModulePlugin)
        .add_systems(FixedUpdate, collect.after(GameplaySystems::Progress));
    app.world_mut().insert_resource(ChestSpots(vec![ChestSpot {
        name: "hall".to_string(),
        kind: "small".to_string(),
        feet: Vec3::new(10.0, 0.0, 0.0),
        yaw: 0.0,
    }]));
    app
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn pile(app: &mut App) -> Entity {
    app.world_mut()
        .query_filtered::<(Entity, &Name), Without<RetiredEntity>>()
        .iter(app.world())
        .find(|(_, name)| name.as_str() == "loot_chest_hall")
        .map(|(entity, _)| entity)
        .expect("the chest's pile")
}

fn opener(app: &mut App, name: &str) -> Entity {
    app.world_mut()
        .spawn((
            Name::new(name.to_string()),
            PlayingCharacter {
                id: CharacterId(format!("{name}-1")),
                name: name.to_string(),
                account: AccountId(name.to_string()),
            },
        ))
        .id()
}

fn open(app: &mut App, pile: Entity, body: Entity) {
    app.world_mut().write_message(LootPileOpened { pile, body });
    tick(app);
}

fn ok(app: &mut App, line: &str) {
    run_command_line(app.world_mut(), line)
        .unwrap_or_else(|error| panic!("`{line}` failed: {error}"));
}

#[test]
fn every_fill_gives_experience_once_and_refills_after_the_opening() {
    let mut app = app();
    tick(&mut app);
    let chest = pile(&mut app);
    assert_eq!(
        app.world().get::<LootPile>(chest).unwrap().items,
        2,
        "150 gold"
    );
    let ada = opener(&mut app, "ada");
    let bob = opener(&mut app, "bob");
    open(&mut app, chest, ada);
    open(&mut app, chest, bob);
    open(&mut app, chest, ada);
    assert_eq!(
        app.world().resource::<Xp>().0,
        [(ada, 60), (bob, 60)],
        "every character once per fill"
    );
    // Emptied by Ada; one second after her opening it fills again.
    set_loot_pile_contents(app.world_mut(), chest, Vec::new());
    for _ in 0..70 {
        tick(&mut app);
    }
    ok(&mut app, "assert.chest_refills hall 2");
    assert_eq!(app.world().get::<LootPile>(chest).unwrap().items, 2);
    open(&mut app, chest, bob);
    assert_eq!(
        app.world().resource::<Xp>().0,
        [(ada, 60), (bob, 60), (bob, 60)],
        "again after the refill"
    );
}

#[test]
fn an_open_chest_waits_to_refill_and_refill_now_skips_the_timer() {
    let mut app = app();
    tick(&mut app);
    let chest = pile(&mut app);
    let ada = opener(&mut app, "ada");
    open(&mut app, chest, ada);
    app.world_mut()
        .get_mut::<LootPile>(chest)
        .unwrap()
        .opened_by = Some(CharacterId("ada-1".to_string()));
    for _ in 0..100 {
        tick(&mut app);
    }
    ok(&mut app, "assert.chest_refills hall 1");
    app.world_mut()
        .get_mut::<LootPile>(chest)
        .unwrap()
        .opened_by = None;
    ok(&mut app, "chests.refill_now");
    tick(&mut app);
    ok(&mut app, "assert.chest_refills hall 2");
}

#[test]
fn a_reset_dungeon_fills_its_chests_again_at_once() {
    let mut app = app();
    app.world_mut().insert_resource(MapAreas(vec![Area {
        id: AreaId("dungeon".to_string()),
        name: "Dungeon".to_string(),
        rules: AreaRules {
            safe: false,
            pvp: true,
            tier: 1,
            max_entry_level: None,
        },
        min: Vec2::new(0.0, -50.0),
        max: Vec2::new(50.0, 50.0),
        home: false,
    }]));
    tick(&mut app);
    let chest = pile(&mut app);
    let ada = opener(&mut app, "ada");
    open(&mut app, chest, ada);
    set_loot_pile_contents(app.world_mut(), chest, Vec::new());
    tick(&mut app);
    ok(&mut app, "assert.chest_refills hall 1");
    app.world_mut().write_message(DungeonReset {
        area: AreaId("dungeon".to_string()),
    });
    tick(&mut app);
    ok(&mut app, "assert.chest_refills hall 2");
    assert_eq!(
        app.world().get::<LootPile>(chest).unwrap().items,
        2,
        "150 gold again"
    );
}
