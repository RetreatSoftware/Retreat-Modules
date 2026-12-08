//! Scaling plan S2: a monster is drawn only where its area's art is wanted, so a machine holding a
//! dungeon's monsters while that dungeon's art is freed loads no monster model.

use retreat_engine_api::{CharacterVisual, WantedArtZones};
use retreat_module_monsters::monster_drawn_here;

use super::{app, find, tick};

#[test]
fn the_rule_draws_only_monsters_in_wanted_areas() {
    let city = WantedArtZones::only(["city"]);
    assert!(!monster_drawn_here(Some(&city), Some("dungeon")));
    assert!(monster_drawn_here(Some(&city), Some("city")));
    assert!(
        monster_drawn_here(Some(&city), None),
        "outside every area: always drawn"
    );
    assert!(monster_drawn_here(
        Some(&WantedArtZones::All),
        Some("dungeon")
    ));
    assert!(
        monster_drawn_here(None, Some("dungeon")),
        "no art zones: always drawn"
    );
}

#[test]
fn a_monster_loses_its_look_while_its_area_is_not_wanted_and_gets_it_back() {
    let mut app = app();
    tick(&mut app);
    app.update();
    let rat = find(app.world_mut(), "monster_den_1").expect("spawned");
    assert!(
        app.world().get::<CharacterVisual>(rat).is_some(),
        "drawn without art zones"
    );

    app.world_mut()
        .insert_resource(WantedArtZones::only(["city"]));
    app.update();
    assert!(
        app.world().get::<CharacterVisual>(rat).is_none(),
        "not drawn while only the city's art is wanted"
    );

    app.world_mut()
        .insert_resource(WantedArtZones::only(["city", "dungeon"]));
    app.update();
    assert!(
        app.world().get::<CharacterVisual>(rat).is_some(),
        "drawn again once its dungeon is wanted"
    );
}
