//! Minimap (crawler plan phase 4): the area this machine's character is in, drawn by the engine's
//! HUD map (`HudKind::Map`, widget [`MINIMAP_WIDGET`], bottom right). UI-drawn marks, no second
//! camera. Render only: derived every frame from shared state, it never changes the game.
//!
//! - **The map** is the character's area (`InArea`, `MapAreas`), scaled the same way on both axes
//!   to fit the square ([`map_point`]): north (−z) up, east (+x) right.
//! - **Walls** are the map's fixed boxes inside the area whose top is at least
//!   [`MinimapConfig::wall_min_height`] above the ground (floors are not drawn).
//! - **Marks**, drawn in this order (the last on top): every entity with the contract's
//!   `MapMarker` that this machine receives and that lies in the same area (by name), then the
//!   character itself (always the last marker, so it is never hidden and scripts can find it).
//!   Marks: the dungeon's entrance and extraction portals (both sent to the whole dungeon), kill
//!   reveals (small and faint: the bible's "briefly and subtly").
//!   What reaches a machine is the server's interest rule, so the minimap shows nothing it should
//!   not know. Party members (crawler phase 5): the party module's `PartyMember` marks, each sent
//!   only to the member who sees it, in yellow.
//! - Hidden while this machine plays no character, and **while item windows are open** (the
//!   engine's `UiGrids` shows any): the windows take the middle of the screen down to the bottom
//!   HUD, and with the map there too they no longer fit beside the top-right readouts (seen in
//!   `expedition_corpse.png`, 2026-11-28); the map comes back when they close.

use bevy::prelude::*;
use retreat_engine_api::{
    AppHudExt, HudAnchor, HudKind, HudMap, HudMapMarker, HudMapRect, HudStyle, HudWidget,
    NetLocalClient, NetPose, PhysicsBody, PhysicsBodyKind, PhysicsShape, RemoveNetEntity,
    RetiredEntity, UiGrids, UiHud,
};
use retreat_gameplay_api::{
    Area, CharacterSize, InArea, MapAreas, MapMarker, MarkerKind, SoloPlayer,
    add_gameplay_contract, local_player_id, playing_body,
};

/// The HUD widget of the minimap.
pub const MINIMAP_WIDGET: &str = "minimap";

/// Looks (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct MinimapConfig {
    /// Width and height in pixels.
    pub size: f32,
    /// A fixed box is a wall when its top is at least this high (metres above 0).
    pub wall_min_height: f32,
    pub background: Color,
    pub wall_color: Color,
    /// (size in pixels, color) of each mark.
    pub self_mark: (f32, Color),
    pub entrance_mark: (f32, Color),
    pub extraction_mark: (f32, Color),
    pub kill_reveal_mark: (f32, Color),
    /// A party member (crawler phase 5).
    pub party_mark: (f32, Color),
}

impl Default for MinimapConfig {
    fn default() -> Self {
        Self {
            size: 200.0,
            wall_min_height: 0.5,
            background: Color::srgba(0.05, 0.06, 0.08, 0.75),
            wall_color: Color::srgb(0.55, 0.55, 0.6),
            self_mark: (9.0, Color::WHITE),
            entrance_mark: (8.0, Color::srgb(0.3, 0.6, 1.0)),
            extraction_mark: (9.0, Color::srgb(0.25, 1.0, 0.45)),
            kill_reveal_mark: (5.0, Color::srgba(1.0, 0.3, 0.25, 0.55)),
            party_mark: (8.0, Color::srgb(1.0, 0.85, 0.2)),
        }
    }
}

/// Adds the minimap.
pub struct MinimapModulePlugin;

impl Plugin for MinimapModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<MinimapConfig>();
        let size = app.world().resource::<MinimapConfig>().size;
        if !(size.is_finite() && size > 0.0) {
            panic!("invalid MinimapConfig: size must be more than 0, got {size}");
        }
        app.register_hud_widget(HudWidget {
            id: MINIMAP_WIDGET,
            anchor: HudAnchor::BottomRight,
            kind: HudKind::Map { size },
            visible: false,
        })
        .add_systems(
            Update,
            draw_minimap.in_set(retreat_engine_api::UiGridSystems::ReadViews),
        );
    }
}

/// Where `position` lies on the map of `area` (0 to 1, x to the right = east, y downwards =
/// south): the area's larger side fills the square, the other is centered. Pure.
pub fn map_point(area: &Area, position: Vec3) -> Vec2 {
    let extent = area.max - area.min;
    let side = extent.max_element().max(f32::EPSILON);
    let origin = (area.min + area.max) / 2.0 - Vec2::splat(side / 2.0);
    (position.xz() - origin) / side
}

/// The walls of `area` among `boxes` (center, half extents): footprints of the boxes that reach
/// `min_height` and touch the area, on the map. Pure.
pub fn wall_rects(
    area: &Area,
    boxes: &[(Vec3, Vec3)],
    min_height: f32,
    color: Color,
) -> Vec<HudMapRect> {
    boxes
        .iter()
        .filter(|(center, half)| center.y + half.y >= min_height)
        .filter(|(center, half)| {
            let low = center.xz() - half.xz();
            let high = center.xz() + half.xz();
            low.cmple(area.max).all() && high.cmpge(area.min).all()
        })
        .map(|(center, half)| HudMapRect {
            min: map_point(area, *center - *half),
            max: map_point(area, *center + *half),
            color,
        })
        .collect()
}

/// The fixed boxes of the world: center and half extents.
fn fixed_boxes(world: &mut World) -> Vec<(Vec3, Vec3)> {
    let mut query = world.query::<(&PhysicsBody, &Transform)>();
    query
        .iter(world)
        .filter(|(body, _)| body.kind == PhysicsBodyKind::Fixed)
        .filter_map(|(body, transform)| match body.shape {
            PhysicsShape::Cuboid { half_extents } => Some((
                transform.translation + body.shape_offset,
                half_extents * transform.scale,
            )),
            _ => None,
        })
        .collect()
}

/// Every frame: the map of this machine's character's area, or hidden.
fn draw_minimap(world: &mut World) {
    let config = world.resource::<MinimapConfig>().clone();
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let playing = player.and_then(|player| playing_body(world, player));
    let area = playing.as_ref().and_then(|(body, _)| {
        let id = world.get::<InArea>(*body)?.0.clone();
        world.resource::<MapAreas>().get(&id.0).cloned()
    });
    let windows_open = world
        .get_resource::<UiGrids>()
        .is_some_and(|grids| grids.views().next().is_some());
    let (Some((body, _)), Some(area), false) = (playing, area, windows_open) else {
        let mut hud = world.resource_mut::<UiHud>();
        if hud
            .widget(MINIMAP_WIDGET)
            .is_some_and(|state| state.visible)
        {
            hud.set_visible(MINIMAP_WIDGET, false).expect("registered");
        }
        return;
    };
    let size = *world.resource::<CharacterSize>();
    let me = world
        .get::<Transform>(body)
        .map_or(Vec3::ZERO, |transform| size.feet(transform.translation));
    let boxes = fixed_boxes(world);
    let mut map = HudMap {
        rects: wall_rects(&area, &boxes, config.wall_min_height, config.wall_color),
        markers: Vec::new(),
    };
    let mut query = world.query_filtered::<(&Name, &MapMarker, &NetPose), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut marks: Vec<(String, MarkerKind, Vec3)> = query
        .iter(world)
        .filter(|(_, _, pose)| area.contains(pose.translation))
        .map(|(name, marker, pose)| (name.to_string(), marker.kind, pose.translation))
        .collect();
    marks.sort_by(|a, b| a.0.cmp(&b.0));
    for (_, kind, at) in marks {
        let (mark_size, color) = match kind {
            MarkerKind::EntrancePortal => config.entrance_mark,
            MarkerKind::ExtractionPortal => config.extraction_mark,
            MarkerKind::KillReveal => config.kill_reveal_mark,
            MarkerKind::PartyMember => config.party_mark,
        };
        map.markers.push(HudMapMarker {
            at: map_point(&area, at),
            size: mark_size,
            color,
        });
    }
    map.markers.push(HudMapMarker {
        at: map_point(&area, me),
        size: config.self_mark.0,
        color: config.self_mark.1,
    });
    let style = HudStyle {
        color: Color::WHITE,
        panel: Some(config.background),
    };
    let mut hud = world.resource_mut::<UiHud>();
    if !hud.has_map(MINIMAP_WIDGET, &map) {
        hud.set_map(MINIMAP_WIDGET, map).expect("registered");
    }
    if !hud.has_style(MINIMAP_WIDGET, style) {
        hud.set_style(MINIMAP_WIDGET, style).expect("registered");
    }
    if !hud
        .widget(MINIMAP_WIDGET)
        .is_some_and(|state| state.visible)
    {
        hud.set_visible(MINIMAP_WIDGET, true).expect("registered");
    }
}
