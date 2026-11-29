//! Progression with only Bevy and the contract crates: experience and levels, the class at 10 and
//! its abilities, stats from levels, class, gear and buffs, and saving.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, CommandResult, RecordKey, RecordStore, SharedMemoryRecordBackend,
    SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_progression::*;

fn classes() -> ClassCatalog {
    let learn = |level, ability: &str, enabled| ClassAbility {
        level,
        ability: ability.to_string(),
        enabled,
    };
    ClassCatalog {
        choose_at_level: 10,
        classes: vec![ClassDef {
            id: "warrior".to_string(),
            name: "Warrior".to_string(),
            per_level: Stats::new(1, 0, 0, 1),
            abilities: vec![
                learn(10, "cleave", true),
                learn(15, "rally", true),
                learn(30, "storm", false),
            ],
        }],
    }
}

fn abilities() -> AbilityCatalog {
    let ability = |id: &str| AbilityDef {
        id: id.to_string(),
        name: id.to_string(),
        mana: 0,
        stamina: 0,
        cooldown_seconds: 1.0,
        effect: AbilityEffect::Heal { amount: 1 },
    };
    AbilityCatalog {
        abilities: vec![ability("cleave"), ability("rally"), ability("storm")],
    }
}

fn app_with(store: RecordStore) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(store)
        .insert_resource(classes())
        .insert_resource(abilities())
        .add_plugins(ProgressionModulePlugin);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

fn app() -> App {
    app_with(RecordStore::in_memory())
}

fn character() -> PlayingCharacter {
    PlayingCharacter {
        id: CharacterId("ada-1".to_string()),
        name: "Ada".to_string(),
        account: AccountId("ada".to_string()),
    }
}

fn body(app: &mut App) -> Entity {
    app.world_mut()
        .spawn((Name::new("ada"), PlayerId(0), character()))
        .id()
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

#[test]
fn experience_raises_levels_on_the_curve_up_to_the_highest() {
    let curve = XpCurve {
        first: 40,
        per_level: 20,
    };
    let mut progress = CharacterProgress {
        level: 1,
        ..Default::default()
    };
    assert_eq!(gain_xp(&mut progress, 39, curve, 60), 0);
    assert_eq!(gain_xp(&mut progress, 1 + 60 + 5, curve, 60), 2);
    assert_eq!(
        (progress.level, progress.xp, progress.xp_to_next),
        (3, 5, 80)
    );
    let mut top = CharacterProgress {
        level: 59,
        ..Default::default()
    };
    gain_xp(&mut top, 1_000_000, curve, 60);
    assert_eq!((top.level, top.xp, top.xp_to_next), (60, 0, 0));
}

#[test]
fn a_new_character_is_a_level_one_adventurer_and_levels_with_experience() {
    let mut app = app();
    let ada = body(&mut app);
    tick(&mut app);
    ok(&mut app, "assert.progress ada 1 0");
    ok(&mut app, "assert.class ada none");
    ok(&mut app, "assert.stats ada 5 5 5 5");
    let stats = *app.world().get::<CharacterStats>(ada).unwrap();
    assert_eq!(stats.max_health, 60 + 5 * 8);
    ok(&mut app, "progression.test_xp 100");
    // 40 to level 2, 60 to level 3.
    ok(&mut app, "assert.progress ada 3 0");
    ok(&mut app, "assert.stats ada 7 7 7 7");
    assert_eq!(
        app.world().get::<CharacterLevel>(ada),
        Some(&CharacterLevel(3))
    );
}

#[test]
fn a_class_is_chosen_at_ten_once_and_brings_its_abilities() {
    let mut app = app();
    let ada = body(&mut app);
    tick(&mut app);
    assert!(run(&mut app, "progression.choose_class warrior").is_err());
    ok(&mut app, "assert.class ada none");
    // Levels 1 to 10 need 9 * 40 + 20 * (0 + ... + 8) = 1080.
    ok(&mut app, "progression.test_xp 1080");
    ok(&mut app, "assert.progress ada 10 0");
    assert!(app.world().get::<KnownAbilities>(ada).unwrap().0.is_empty());
    assert!(run(&mut app, "progression.choose_class wizard").is_err());
    ok(&mut app, "progression.choose_class warrior");
    ok(&mut app, "assert.class ada warrior");
    ok(&mut app, "assert.knows ada cleave");
    assert!(run(&mut app, "assert.knows ada rally").is_err());
    // Class gains count for every level: 5 + 9 + 10.
    ok(&mut app, "assert.stats ada 24 14 14 24");
    assert!(
        run(&mut app, "progression.choose_class warrior").is_err(),
        "only once"
    );
    // Level 15 brings the next; 30's is off.
    ok(&mut app, "progression.test_xp 100000");
    ok(&mut app, "assert.knows ada rally");
    assert!(run(&mut app, "assert.knows ada storm").is_err());
}

#[test]
fn gear_and_buffs_add_their_stats() {
    let mut app = app();
    let ada = body(&mut app);
    let equipment = ItemContainer {
        id: container_id(ContainerKind::Equipment, &character().id),
        kind: ContainerKind::Equipment,
        title: "Equipment".to_string(),
        layout: ContainerLayout::Equipment,
        character: character().id,
        only_in_safe_area: false,
        drop_command: "equipment.put".to_string(),
        record_owner: "character/ada-1".to_string(),
        record_part: "equipment".to_string(),
    };
    spawn_container(app.world_mut(), equipment.clone(), PlayerId(0), None);
    spawn_item(
        app.world_mut(),
        PlacedItem {
            item: GridItem {
                uid: ItemUid(9),
                base: "helmet".to_string(),
                rarity: "rare".to_string(),
                affixes: vec![
                    RolledAffix {
                        affix: "vitality".to_string(),
                        value: 3,
                    },
                    RolledAffix {
                        affix: "luck".to_string(),
                        value: 50,
                    },
                ],
                level_requirement: 1,
                quantity: 1,
                size: UVec2::ONE,
            },
            place: ItemPlace {
                container: equipment.id.clone(),
                x: EquipSlot::Head.index(),
                y: 0,
                rotated: false,
            },
        },
        PlayerId(0),
    );
    app.world_mut()
        .entity_mut(ada)
        .insert(ActiveBuffs(vec![Buff {
            ability: "rally".to_string(),
            stat: StatKind::Strength,
            amount: 4,
            ticks_left: 100,
        }]));
    tick(&mut app);
    tick(&mut app);
    ok(&mut app, "assert.stats ada 9 5 5 8");
}

#[test]
fn progress_is_saved_and_comes_back() {
    let shared = SharedMemoryRecordBackend::default();
    let store = || RecordStore::new(Box::new(shared.clone()));
    let mut app = app_with(store());
    body(&mut app);
    tick(&mut app);
    ok(&mut app, "progression.test_xp 1100");
    ok(&mut app, "progression.choose_class warrior");
    let saved = store()
        .read(&RecordKey::new("character/ada-1", PROGRESS_RECORD_PART))
        .unwrap()
        .expect("saved");
    assert_eq!(saved.data["level"], 10);
    assert_eq!(saved.data["class"], "warrior");
    let mut again = app_with(store());
    body(&mut again);
    tick(&mut again);
    ok(&mut again, "assert.progress ada 10 20");
    ok(&mut again, "assert.class ada warrior");
}

/// The sound ids asked for since the last call, with whether they are placed in the world.
fn heard(app: &mut App) -> Vec<(String, bool)> {
    std::mem::take(
        &mut app
            .world_mut()
            .resource_mut::<retreat_engine_api::SoundEvents>()
            .requests,
    )
    .into_iter()
    .map(|event| (event.id, event.at.is_some()))
    .collect()
}

fn app_with_sound(sound: Option<SoundCue>) -> App {
    let mut app = App::new();
    app.insert_resource(ProgressionConfig {
        level_up_sound: sound,
        ..ProgressionConfig::default()
    });
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(RecordStore::in_memory())
        .insert_resource(classes())
        .insert_resource(abilities())
        .add_plugins(ProgressionModulePlugin);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

#[test]
fn a_level_up_is_heard_once_by_its_player_only() {
    let mut app = app_with_sound(Some(SoundCue::new("sounds/level_up.wav", 0.5)));
    body(&mut app);
    // Another player's body levels silently here.
    app.world_mut().spawn((
        Name::new("bob"),
        PlayerId(1),
        PlayingCharacter {
            id: CharacterId("bob-1".to_string()),
            name: "Bob".to_string(),
            account: AccountId("bob".to_string()),
        },
    ));
    tick(&mut app);
    tick(&mut app);
    assert!(heard(&mut app).is_empty(), "the first sight is silent");
    // Two levels in one tick: one sound, for the level reached.
    ok(&mut app, "progression.test_xp 100");
    assert_eq!(heard(&mut app), [("level/ada/3".to_string(), false)]);
    for _ in 0..10 {
        tick(&mut app);
    }
    assert!(heard(&mut app).is_empty(), "a level up is heard once");
    ok(&mut app, "progression.test_xp 80");
    assert_eq!(heard(&mut app), [("level/ada/4".to_string(), false)]);
}

#[test]
fn level_ups_are_silent_by_default() {
    let mut app = app_with_sound(None);
    body(&mut app);
    tick(&mut app);
    ok(&mut app, "progression.test_xp 100");
    ok(&mut app, "assert.progress ada 3 0");
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid ProgressionConfig: level_up_sound")]
fn a_too_loud_level_up_names_its_field() {
    let _ = app_with_sound(Some(SoundCue::new("sounds/level_up.wav", 99.0)));
}
