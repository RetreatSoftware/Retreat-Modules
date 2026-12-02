//! How portals look, and when the "Portal" panel and its notice show. Render only.

use bevy::prelude::*;
use retreat_engine_api::{BoxVisual, HudStyle, NetLocalClient, UiHud, UiPanels, VisualMotion};
use retreat_gameplay_api::{
    CharacterSize, DungeonEntrances, EntryPortalSpots, MapMarker, MarkerKind, SoloPlayer,
    local_player_id, playing_body,
};

use crate::{EXIT_PANEL, NOTICE_WIDGET, PANEL, PortalNotice, WayOut};

/// The look of a city portal (render only; one per spot of the loaded map).
#[derive(Component)]
pub(crate) struct CityPortalLook;

const PORTAL_COLOR: Color = Color::srgb(0.55, 0.3, 1.0);
const ENTRANCE_COLOR: Color = Color::srgb(0.3, 0.6, 1.0);
const NOTICE_COLOR: Color = Color::srgb(1.0, 0.75, 0.3);
const NOTICE_PANEL: Color = Color::srgba(0.05, 0.05, 0.08, 0.7);

/// A tall glowing gate at every city portal, made again when the map changes.
pub(crate) fn place_city_portals(
    spots: Res<EntryPortalSpots>,
    looks: Query<Entity, With<CityPortalLook>>,
    mut commands: Commands,
) {
    if !spots.is_changed() {
        return;
    }
    for look in &looks {
        commands.entity(look).despawn();
    }
    for spot in &spots.0 {
        commands.spawn((
            Name::new(format!("entry_portal_look_{}", spot.name)),
            CityPortalLook,
            BoxVisual {
                size: Vec3::new(1.6, 2.6, 0.3),
                color: PORTAL_COLOR,
                glow: 1.5,
            },
            Transform::from_translation(spot.position + Vec3::Y * 1.3),
        ));
    }
}

/// A dungeon's entrance portal: a glowing blue gate that turns slowly.
pub(crate) fn dress_entrance_portals(
    markers: Query<(Entity, &MapMarker), Added<MapMarker>>,
    mut commands: Commands,
) {
    for (entity, marker) in &markers {
        if marker.kind != MarkerKind::EntrancePortal {
            continue;
        }
        commands.entity(entity).insert((
            BoxVisual {
                // Centered on the floor at the arrival point: twice as tall as what shows.
                size: Vec3::new(1.2, 4.4, 0.2),
                color: ENTRANCE_COLOR,
                glow: 1.2,
            },
            VisualMotion {
                turn: 0.8,
                bob_height: 0.0,
                bob_seconds: 1.0,
            },
        ));
    }
}

/// The "Portal" panel shows while this machine's character stands in a city portal, the
/// "Entrance" panel while it stands in a dungeon entrance with its way out open; the last refusal
/// shows at the top center while it stands in either.
pub(crate) fn show_panel(world: &mut World) {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let size = *world.resource::<CharacterSize>();
    let place = player
        .and_then(|player| playing_body(world, player))
        .and_then(|(body, _)| {
            let feet = size.feet(world.get::<Transform>(body)?.translation);
            let in_city_portal = crate::portal_place::entry_place_near(world, feet).is_some();
            let in_entrance = world.resource::<DungeonEntrances>().near(feet).is_some();
            let way_out = world.get::<WayOut>(body).is_some();
            let text = world
                .get::<PortalNotice>(body)
                .map_or(String::new(), |notice| notice.text.clone());
            Some((
                in_city_portal,
                in_entrance && way_out,
                in_city_portal || in_entrance,
                text,
            ))
        });
    let (enter, leave, near, text) = place.unwrap_or((false, false, false, String::new()));
    for (panel, wanted) in [(PANEL, enter), (EXIT_PANEL, leave)] {
        if world.resource::<UiPanels>().is_visible(panel) != wanted {
            world
                .resource_mut::<UiPanels>()
                .set_visible(panel, wanted)
                .expect("registered");
        }
    }
    let text = if near { text } else { String::new() };
    let mut hud = world.resource_mut::<UiHud>();
    if !hud.has_text(NOTICE_WIDGET, &text) {
        hud.set_text(NOTICE_WIDGET, text).expect("registered");
    }
    let style = HudStyle {
        color: NOTICE_COLOR,
        panel: Some(NOTICE_PANEL),
    };
    if !hud.has_style(NOTICE_WIDGET, style) {
        hud.set_style(NOTICE_WIDGET, style).expect("registered");
    }
    if !hud.widget(NOTICE_WIDGET).is_some_and(|state| state.visible) {
        hud.set_visible(NOTICE_WIDGET, true).expect("registered");
    }
}
