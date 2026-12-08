//! Areas (crawler plan, phase 1): the loaded map's areas (`MapAreas`, map data: the safe city,
//! dungeons with tier and maximum entry level) and which one each character is in.
//!
//! - **Exactly one area per character** ([`InArea`], shared state): every tick a character in an
//!   area's rectangle is in that area ([`area_for`]); one outside every rectangle (falling, between
//!   areas) keeps the area it had, and a new one outside every area is in the home area; a pending
//!   `PhysicsTeleport` counts as where the character is. The rule runs the same way on the server
//!   and on clients.
//! - `areas.move <player> <area>` puts a character at a spawn point of another area (the one
//!   farthest from others, like spawning). Decided where the game is decided; clients cannot send
//!   it (portals will, in a later phase, through their own rules).
//! - This machine's player sees the name of its area at the top left (`AreasConfig::show_area_name`).
//! - **Interest** (crawler plan phase 3, engine CE3): where the game is decided, every replicated
//!   thing in the world (a moving body, or an entity with a `NetPose`) gets the engine's
//!   `NetInterestZone` of the area it stands in (a character: its `InArea`), and every player's
//!   character is its client's `NetViewer`; the engine then sends a client only what is in its
//!   character's area and within [`AreasConfig::interest_radius`] of it (the city does not receive
//!   the dungeon's monsters). A thing outside every area keeps its last zone.
//! - **Test travel** (until the portals of phase 4): with [`AreasConfig::test_travel`] listed, a
//!   "Travel (test)" panel moves this machine's character with `areas.travel_test <area>`, a player
//!   request clients may send.
//!
//! - **Map pieces only where needed** (scaling plan S1, 2026-12-07; on with
//!   [`AreasConfig::unload_unneeded_areas`]): fixed map pieces inside an area are tagged with the
//!   engine's `MapZone` of that area, and the engine's `ActiveMapZones` is the areas this machine
//!   needs ([`needed_areas`]): where the game is decided the home area, every character's area and
//!   every moving body's area; on a network client its own character's area (home without one).
//!   The engine keeps the other areas' pieces out of physics and drawing. Rules in `src/zones.rs`.
//!
//! - **Art only where needed** (scaling plan S2, 2026-12-07; on with
//!   [`AreasConfig::stream_area_art`]): the engine's `WantedArtZones` is the own character's area
//!   (home without one) plus the destination of every door within
//!   [`AreasConfig::art_preload_radius`]; `RequiredArtZones` is the own character's area (the
//!   engine's loading screen holds the player until it is drawn). Rules in `src/art.rs`.
//!
//! The city and the dungeons are areas of one physics world for now; this module is the seam where
//! areas later move to servers of their own.

mod art;
mod commands;
mod hud;
mod interest;
mod zones;

use bevy::prelude::*;
use retreat_engine_api::{
    ActiveMapZones, AppCommandExt, AppHudExt, AppNetExt, AppUiExt, ArtZoneSystems, HudAnchor,
    HudKind, HudWidget, MapZoneSystems, NetInterestRadius, PanelAnchor, PanelDirection,
    PhysicsTeleport, RequiredArtZones, UiPanel, WantedArtZones,
};
use retreat_gameplay_api::{
    Area, AreaId, CharacterSize, GameplaySystems, InArea, MapAreas, PlayerId, add_gameplay_contract,
};

pub use art::{ArtAreas, ArtDoor, wanted_art_areas};
pub use hud::AREA_NAME_WIDGET;
pub use zones::{ZoneRole, needed_areas};

/// Insert before adding the plugin to change it.
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct AreasConfig {
    /// Show this machine's area name at the top left.
    pub show_area_name: bool,
    /// How far a client sees in its area (metres; `None`: the whole area). Placeholder.
    pub interest_radius: Option<f32>,
    /// Test travel buttons: (label, area id). Empty: no panel, and clients cannot travel.
    pub test_travel: Vec<(String, String)>,
    /// Keep map pieces of areas nobody needs out of physics and drawing (engine map zones; rules
    /// in `src/zones.rs`). Off: every piece is always present.
    pub unload_unneeded_areas: bool,
    /// Load each area's art only where this machine needs it and free it when it does not (engine art
    /// zones; rules in `src/art.rs`). Off: the engine's default, every registered zone placed.
    pub stream_area_art: bool,
    /// How near a door (gate, portal, entrance, extraction spot) the own character's feet must be
    /// for the art of the area it leads to to load ahead (metres). Placeholder.
    pub art_preload_radius: f32,
}

impl Default for AreasConfig {
    fn default() -> Self {
        Self {
            show_area_name: true,
            interest_radius: Some(60.0),
            test_travel: Vec::new(),
            unload_unneeded_areas: false,
            stream_area_art: false,
            art_preload_radius: 12.0,
        }
    }
}

/// The area a character at `feet` is in, given the area it had: the area whose rectangle holds
/// it, else the one it had, else the home area. Pure.
pub fn area_for<'a>(areas: &'a MapAreas, feet: Vec3, had: Option<&AreaId>) -> Option<&'a Area> {
    areas
        .at(feet)
        .or_else(|| had.and_then(|id| areas.get(&id.0)))
        .or_else(|| areas.home())
}

/// Adds areas and the `areas.*` commands.
pub struct AreasModulePlugin;

impl Plugin for AreasModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<AreasConfig>();
        let config = app.world().resource::<AreasConfig>().clone();
        app.register_command(
            "areas.move",
            "areas.move <player> <area>",
            commands::move_command,
        )
        .register_command("areas.list", "areas.list", commands::list_command)
        .register_command(
            "assert.area",
            "assert.area <player id|me|body name> <area>",
            commands::assert_area_command,
        )
        .register_hud_widget(HudWidget {
            id: AREA_NAME_WIDGET,
            anchor: HudAnchor::TopLeft,
            kind: HudKind::Text { font_size: 20.0 },
            visible: false,
        })
        .insert_resource(NetInterestRadius(config.interest_radius))
        .add_systems(
            FixedUpdate,
            // After spawning (Act) so a new character has its area in the tick it appears.
            (keep_characters_in_areas, interest::zone_everything)
                .chain()
                .after(GameplaySystems::Act),
        );
        if !config.test_travel.is_empty() {
            app.register_command(
                "areas.travel_test",
                "areas.travel_test <area>",
                commands::travel_test_command,
            )
            .allow_client_command("areas.travel_test")
            .register_panel(UiPanel {
                id: interest::TRAVEL_PANEL,
                title: Some("Travel (test)"),
                anchor: PanelAnchor::TopLeft,
                direction: PanelDirection::Row,
                entries: interest::travel_entries(&config.test_travel),
                visible: false,
            })
            .add_systems(Update, interest::show_travel_panel);
        }
        if config.unload_unneeded_areas {
            app.init_resource::<ActiveMapZones>()
                .configure_sets(
                    FixedUpdate,
                    // Teleports of the tick (arrivals, deaths, returns) are written by then.
                    MapZoneSystems.after(GameplaySystems::Respawned),
                )
                .add_systems(
                    FixedUpdate,
                    (zones::tag_map_pieces, zones::decide_map_zones)
                        .chain()
                        .after(keep_characters_in_areas)
                        .in_set(MapZoneSystems),
                );
        }
        if config.stream_area_art {
            app.init_resource::<WantedArtZones>()
                .init_resource::<RequiredArtZones>()
                .add_systems(Update, art::decide_art_zones.in_set(ArtZoneSystems));
        }
        if config.show_area_name {
            app.add_systems(Update, hud::show_area_name);
        }
    }
}

/// What `keep_characters_in_areas` reads and writes of a character.
type CharacterArea = (
    Entity,
    &'static Transform,
    Option<&'static PhysicsTeleport>,
    Option<&'static mut InArea>,
);

/// Gives every character the area it is in (only when that changes).
fn keep_characters_in_areas(
    areas: Res<MapAreas>,
    size: Res<CharacterSize>,
    mut commands: Commands,
    mut characters: Query<CharacterArea, With<PlayerId>>,
) {
    if areas.0.is_empty() {
        return;
    }
    for (entity, transform, teleport, current) in &mut characters {
        // A teleport not applied yet (it is applied in the physics step) already decides the area.
        let center = teleport.map_or(transform.translation, |teleport| teleport.0);
        let feet = size.feet(center);
        let had = current.as_ref().map(|area| &area.0);
        let Some(area) = area_for(&areas, feet, had) else {
            continue;
        };
        match current {
            Some(mut current) if current.0 != area.id => current.0 = area.id.clone(),
            Some(_) => {}
            None => {
                commands.entity(entity).insert(InArea(area.id.clone()));
            }
        }
    }
}
