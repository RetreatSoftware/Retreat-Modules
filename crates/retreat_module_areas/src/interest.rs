//! Interest zones and viewers for the engine (see the module docs), and the test travel panel.

use bevy::prelude::*;
use retreat_engine_api::{
    NetInterestZone, NetLocalClient, NetPose, NetViewer, PhysicsBody, PhysicsBodyKind,
    RemoveNetEntity, RetiredEntity, UiButtonEntry, UiPanels,
};
use retreat_gameplay_api::{
    InArea, MapAreas, PlayerId, SoloPlayer, is_authority, local_player_id, playing_body,
};

pub(crate) const TRAVEL_PANEL: &str = "areas_travel_test";

/// Panel entries live as long as the app; made once at startup from the config.
pub(crate) fn travel_entries(travel: &[(String, String)]) -> &'static [UiButtonEntry] {
    let leak = |text: String| -> &'static str { Box::leak(text.into_boxed_str()) };
    let entries: Vec<UiButtonEntry> = travel
        .iter()
        .map(|(label, area)| UiButtonEntry {
            id: leak(area.clone()),
            label: leak(label.clone()),
            command_line: leak(format!("areas.travel_test {area}")),
        })
        .collect();
    Box::leak(entries.into_boxed_slice())
}

/// Every replicated thing gets the zone of its area; players' characters are their viewers.
pub(crate) fn zone_everything(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let areas = world.resource::<MapAreas>().clone();
    if areas.0.is_empty() {
        return;
    }
    let mut query = world.query_filtered::<(
        Entity,
        &Transform,
        Option<&InArea>,
        Option<&PhysicsBody>,
        Has<NetPose>,
        Option<&PlayerId>,
        Option<&NetInterestZone>,
        Option<&NetViewer>,
    ), (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let mut changes: Vec<(Entity, Option<NetInterestZone>, Option<NetViewer>)> = Vec::new();
    for (entity, transform, in_area, body, posed, player, zone, viewer) in query.iter(world) {
        let moving = body.is_some_and(|body| body.kind != PhysicsBodyKind::Fixed);
        if !(moving || posed || in_area.is_some()) {
            continue;
        }
        let wanted_zone = in_area
            .map(|area| area.0.0.clone())
            .or_else(|| {
                areas
                    .at(transform.translation)
                    .map(|area| area.id.0.clone())
            })
            .map(NetInterestZone);
        let zone_change = wanted_zone.filter(|wanted| Some(wanted) != zone);
        let viewer_change = player
            .map(|player| NetViewer {
                client_id: player.0,
            })
            .filter(|wanted| Some(wanted) != viewer);
        if zone_change.is_some() || viewer_change.is_some() {
            changes.push((entity, zone_change, viewer_change));
        }
    }
    for (entity, zone, viewer) in changes {
        let mut entity = world.entity_mut(entity);
        if let Some(zone) = zone {
            entity.insert(zone);
        }
        if let Some(viewer) = viewer {
            entity.insert(viewer);
        }
    }
}

/// The test travel panel shows while this machine plays.
pub(crate) fn show_travel_panel(world: &mut World) {
    let wanted = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )
    .is_some_and(|player| playing_body(world, player).is_some());
    if world.resource::<UiPanels>().is_visible(TRAVEL_PANEL) != wanted {
        world
            .resource_mut::<UiPanels>()
            .set_visible(TRAVEL_PANEL, wanted)
            .expect("registered");
    }
}
