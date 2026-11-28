//! The minimap with only Bevy and the contract crates: where things land on the map, which walls are
//! drawn, the character first, marks of its own area only, hidden without a character.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetPose, PhysicsBody, PhysicsBodyKind, PhysicsShape, UiHud,
};
use retreat_gameplay_api::*;
use retreat_module_minimap::*;

fn dungeon() -> Area {
    Area {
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
        home: false,
    }
}

#[test]
fn the_larger_side_fills_the_map_and_the_other_is_centered() {
    let area = dungeon();
    // 60 x 50 m: x fills 0..1, z is centered (from 5/60 to 55/60).
    assert_eq!(
        map_point(&area, Vec3::new(470.0, 3.0, -25.0)),
        Vec2::new(0.0, 5.0 / 60.0)
    );
    assert_eq!(
        map_point(&area, Vec3::new(530.0, 0.0, 25.0)),
        Vec2::new(1.0, 55.0 / 60.0)
    );
    assert_eq!(
        map_point(&area, Vec3::new(500.0, 0.0, 0.0)),
        Vec2::splat(0.5)
    );
}

#[test]
fn walls_are_the_tall_boxes_that_touch_the_area() {
    let area = dungeon();
    let boxes = [
        // The floor: its top is 0.
        (Vec3::new(500.0, -1.0, 0.0), Vec3::new(30.0, 1.0, 25.0)),
        // A wall inside.
        (Vec3::new(490.5, 2.0, -14.5), Vec3::new(0.5, 2.0, 10.5)),
        // A tall box in the city, far away.
        (Vec3::new(0.0, 2.0, 0.0), Vec3::new(5.0, 2.0, 5.0)),
    ];
    let walls = wall_rects(&area, &boxes, 0.5, Color::WHITE);
    assert_eq!(walls.len(), 1);
    assert_eq!(walls[0].min, map_point(&area, Vec3::new(490.0, 0.0, -25.0)));
}

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .add_plugins(MinimapModulePlugin);
    let mut city = dungeon();
    city.id = AreaId("city".to_string());
    city.min = Vec2::splat(-40.0);
    city.max = Vec2::splat(40.0);
    city.home = true;
    city.rules.safe = true;
    city.rules.pvp = false;
    app.insert_resource(MapAreas(vec![city, dungeon()]))
        .insert_resource(SoloPlayer(Some(PlayerId(0))));
    app
}

fn mark(app: &mut App, name: &str, kind: MarkerKind, at: Vec3) {
    app.world_mut().spawn((
        Name::new(name.to_string()),
        MapMarker { kind },
        NetPose::at(at),
    ));
}

#[test]
fn the_map_shows_the_marks_of_its_area_then_the_character_on_top() {
    let mut app = app();
    app.update();
    assert!(
        !app.world()
            .resource::<UiHud>()
            .widget(MINIMAP_WIDGET)
            .unwrap()
            .visible,
        "hidden while nobody plays"
    );
    app.world_mut().spawn((
        PlayerId(0),
        PlayingCharacter {
            id: CharacterId("ada-1".to_string()),
            name: "Ada".to_string(),
            account: AccountId("ada".to_string()),
        },
        Transform::from_xyz(500.0, 0.9, 0.0),
        InArea(AreaId("dungeon".to_string())),
    ));
    app.world_mut().spawn((
        PhysicsBody {
            kind: PhysicsBodyKind::Fixed,
            shape: PhysicsShape::Cuboid {
                half_extents: Vec3::new(0.5, 2.0, 10.0),
            },
            shape_offset: Vec3::ZERO,
        },
        Transform::from_xyz(490.5, 2.0, -15.0),
    ));
    mark(
        &mut app,
        "entrance_1",
        MarkerKind::EntrancePortal,
        Vec3::new(474.0, 0.0, 0.0),
    );
    mark(
        &mut app,
        "extraction_1",
        MarkerKind::ExtractionPortal,
        Vec3::new(526.0, 0.0, 18.0),
    );
    mark(
        &mut app,
        "reveal_1",
        MarkerKind::KillReveal,
        Vec3::new(510.0, 0.0, -5.0),
    );
    mark(
        &mut app,
        "entrance_2",
        MarkerKind::EntrancePortal,
        Vec3::new(0.0, 0.0, 0.0),
    );
    app.update();
    let state = app
        .world()
        .resource::<UiHud>()
        .widget(MINIMAP_WIDGET)
        .unwrap()
        .clone();
    assert!(state.visible);
    assert_eq!(state.map.rects.len(), 1, "one wall");
    assert_eq!(
        state.map.markers.len(),
        4,
        "self and the three dungeon marks, not the city's"
    );
    assert_eq!(
        state.map.markers[3].at,
        Vec2::splat(0.5),
        "the character last, on top"
    );
    let config = MinimapConfig::default();
    assert_eq!(state.map.markers[0].color, config.entrance_mark.1);
    assert_eq!(state.map.markers[1].color, config.extraction_mark.1);
    assert_eq!(state.map.markers[2].color, config.kill_reveal_mark.1);
    assert!(
        config.kill_reveal_mark.0 < config.self_mark.0,
        "a kill reveal is a small, faint mark"
    );
    // Item windows open: the map makes room for them.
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
    assert!(
        !app.world()
            .resource::<UiHud>()
            .widget(MINIMAP_WIDGET)
            .unwrap()
            .visible
    );
}
