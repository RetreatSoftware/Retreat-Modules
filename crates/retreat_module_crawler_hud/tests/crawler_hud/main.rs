//! The crawler HUD with only Bevy and the contract crates: bar fills and lines from the character's
//! state, parts hidden when their state is absent, the area's newest announcement.

use bevy::prelude::*;
use retreat_engine_api::{CommandRegistry, NetPose, UiHud};
use retreat_gameplay_api::*;
use retreat_module_crawler_hud::*;

fn catalog() -> AbilityCatalog {
    let ability = |id: &str, name: &str| AbilityDef {
        id: id.to_string(),
        name: name.to_string(),
        mana: 0,
        stamina: 0,
        cooldown_seconds: 6.0,
        effect: AbilityEffect::Heal { amount: 1 },
    };
    AbilityCatalog {
        abilities: vec![ability("cleave", "Cleave"), ability("war_cry", "War cry")],
    }
}

#[test]
fn bars_and_lines_are_pure_rules() {
    assert_eq!(bar_fill(30, 120), 0.25);
    assert_eq!(bar_fill(5, 0), 0.0);
    assert_eq!(bar_fill(9, 4), 1.0);
    let mut cooldowns = AbilityCooldowns::default();
    let keys: Vec<String> = ["1", "2", "3", "4"].map(String::from).to_vec();
    cooldowns.start("war_cry", 700);
    let known = vec!["cleave".to_string(), "war_cry".to_string()];
    assert_eq!(
        ability_line(&known, &cooldowns, &catalog(), 1.0 / 64.0, &keys),
        "1 Cleave ready   2 War cry 11 s"
    );
    assert_eq!(
        ability_line(&known, &cooldowns, &catalog(), 1.0 / 64.0, &keys[..1]),
        "1 Cleave ready"
    );
    assert_eq!(protection_line(130, 1.0 / 64.0), "Protected 3 s");
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(catalog())
        .add_plugins(CrawlerHudModulePlugin);
    app.insert_resource(MapAreas(vec![Area {
        id: AreaId("dungeon".to_string()),
        name: "Dungeon".to_string(),
        rules: AreaRules {
            safe: false,
            pvp: true,
            tier: 1,
            max_entry_level: None,
        },
        min: Vec2::new(470.0, -25.0),
        max: Vec2::new(530.0, 25.0),
        home: true,
    }]))
    .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

fn widget(app: &App, id: &str) -> retreat_engine_api::HudState {
    app.world().resource::<UiHud>().widget(id).unwrap().clone()
}

#[test]
fn the_hud_follows_the_character_and_hides_what_it_lacks() {
    let mut app = app();
    let covered = app.world().resource::<ReadoutsCovered>().clone();
    for fact in [
        ReadoutFact::Health,
        ReadoutFact::Vitals,
        ReadoutFact::Progress,
        ReadoutFact::Abilities,
    ] {
        assert!(
            covered.covers(fact),
            "the text readout of {fact:?} steps aside"
        );
    }
    let mut health = Health::full(120);
    health.apply_damage(30);
    let body = app
        .world_mut()
        .spawn((
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
            Transform::from_xyz(500.0, 0.9, 0.0),
            InArea(AreaId("dungeon".to_string())),
            health,
            Vitals::full(80, 0),
            CharacterProgress {
                level: 3,
                xp: 15,
                xp_to_next: 60,
                class: None,
            },
            Protection { ticks_left: 64 },
        ))
        .id();
    // An older long-lived notice (an extraction portal, 90 s, 30 s gone) and a newer short one (an
    // arrival, 20 s, just made): the newer shows. One in another area never does.
    let mut old = Announcement::new("old", 5760);
    old.ticks_left = 3840;
    app.world_mut()
        .spawn((old, NetPose::at(Vec3::new(480.0, 0.0, 0.0))));
    app.world_mut().spawn((
        Announcement::new("Someone arrived", 1280),
        NetPose::at(Vec3::new(474.0, 0.0, 0.0)),
    ));
    app.world_mut().spawn((
        Announcement::new("elsewhere", 100),
        NetPose::at(Vec3::new(0.0, 0.0, 0.0)),
    ));
    app.update();
    let health = widget(&app, HEALTH_WIDGET);
    assert!(health.visible);
    assert_eq!(health.text, "90 / 120", "numbers only on health");
    assert!(widget(&app, STAMINA_WIDGET).text.is_empty());
    assert_eq!(health.fill, 0.75);
    assert_eq!(widget(&app, STAMINA_WIDGET).fill, 1.0);
    assert!(!widget(&app, MANA_WIDGET).visible, "no mana pool: no bar");
    let xp = widget(&app, XP_WIDGET);
    assert!(xp.text.is_empty(), "the level is the badge's");
    assert_eq!(xp.fill, 0.25);
    assert_eq!(widget(&app, LEVEL_WIDGET).text, "3");
    // One stack with its badge: the bars share one frame, the badge beside it.
    for id in [HEALTH_WIDGET, STAMINA_WIDGET, MANA_WIDGET, XP_WIDGET] {
        assert!(
            matches!(
                widget(&app, id).widget.kind,
                retreat_engine_api::HudKind::Bar {
                    stack: Some(VITALS_STACK),
                    ..
                }
            ),
            "{id} is in the vitals stack"
        );
    }
    assert!(matches!(
        widget(&app, LEVEL_WIDGET).widget.kind,
        retreat_engine_api::HudKind::Badge {
            stack: VITALS_STACK,
            ..
        }
    ));
    assert!(!widget(&app, ABILITIES_WIDGET).visible, "no abilities yet");
    assert_eq!(widget(&app, PROTECTION_WIDGET).text, "Protected 1 s");
    assert_eq!(
        widget(&app, ANNOUNCEMENT_WIDGET).text,
        "Someone arrived",
        "the newest here"
    );
    app.world_mut()
        .entity_mut(body)
        .remove::<Protection>()
        .insert(KnownAbilities(vec!["cleave".to_string()]));
    app.update();
    assert!(!widget(&app, PROTECTION_WIDGET).visible);
    assert_eq!(widget(&app, ABILITIES_WIDGET).text, "1 Cleave ready");
    // Item windows open: the bottom lines step aside, the protection and announcement stay.
    let mut grids = retreat_engine_api::UiGrids::default();
    grids.set_view(
        "bag",
        retreat_engine_api::UiGridView {
            title: "Bag".to_string(),
            columns: 2,
            rows: 2,
            visible_rows: 0,
            shape: retreat_engine_api::UiGridShape::Cells,
            items: Vec::new(),
            drop_command: "bag.put".to_string(),
            order: 0,
            footer: String::new(),
        },
    );
    app.insert_resource(grids);
    app.update();
    for id in [
        LEVEL_WIDGET,
        HEALTH_WIDGET,
        STAMINA_WIDGET,
        XP_WIDGET,
        ABILITIES_WIDGET,
    ] {
        assert!(!widget(&app, id).visible, "{id} steps aside");
    }
    assert!(widget(&app, ANNOUNCEMENT_WIDGET).visible);
}

#[test]
fn a_channel_shows_a_filling_bar_and_its_cancel_notice_for_a_few_seconds() {
    let mut channel = Channel::start(ChannelAction::Extract, 200, Vec3::ZERO);
    assert_eq!(channel_line(&channel), "Extracting 0%");
    channel.ticks_left = 100;
    assert_eq!(channel_line(&channel), "Extracting 50%");
    channel.ticks_left = 1;
    assert_eq!(channel_line(&channel), "Extracting 99%");
    assert!(channel_notice_visible(0.0));
    assert!(channel_notice_visible(2.9));
    assert!(!channel_notice_visible(3.0));

    let mut app = app();
    let body = app
        .world_mut()
        .spawn((
            PlayerId(0),
            PlayingCharacter {
                id: CharacterId("ada-1".to_string()),
                name: "Ada".to_string(),
                account: AccountId("ada".to_string()),
            },
            InArea(AreaId("dungeon".to_string())),
        ))
        .id();
    app.update();
    assert!(!widget(&app, CHANNEL_WIDGET).visible, "no channel, no bar");
    app.world_mut().entity_mut(body).insert(Channel::start(
        ChannelAction::Extract,
        200,
        Vec3::ZERO,
    ));
    app.update();
    let bar = widget(&app, CHANNEL_WIDGET);
    assert!(bar.visible);
    assert_eq!(bar.text, "Extracting 0%");
    app.world_mut()
        .entity_mut(body)
        .remove::<Channel>()
        .insert(ChannelNotice {
            text: "Cancelled: you moved".to_string(),
            serial: 1,
        });
    app.update();
    assert!(!widget(&app, CHANNEL_WIDGET).visible);
    let notice = widget(&app, CHANNEL_NOTICE_WIDGET);
    assert!(notice.visible);
    assert_eq!(notice.text, "Cancelled: you moved");
    assert!(
        retreat_engine_api::ui_text_width("Cancelled: you were hit", 18.0)
            <= retreat_engine_api::HUD_TEXT_WIDTH
    );
}
