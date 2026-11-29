//! Every tick where the game is decided: the party book follows who plays, bodies carry their
//! `PartyMember`, each player's `PartyView` and the members' minimap marks follow the book. Every
//! frame on this machine: the panel and the HUD line.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    HudStyle, NetPose, NetPrivateTo, NetZoneWide, RemoveNetEntity, RemovePhysicsBody,
    RetiredEntity, UiHud, UiPanels,
};
use retreat_gameplay_api::{
    CharacterId, CharacterSize, MapMarker, MarkerKind, PartyMember, PlayerId, PlayingCharacter,
    is_authority, named_entity,
};

use crate::commands::own_view;
use crate::{PANEL, PARTY_WIDGET, PartyBook, PartyView, party_mark_name, party_view_name};

/// Whether this machine's player asked for the "Party" panel (UI state of this machine).
#[derive(Resource, Debug, Default, Clone, Copy, PartialEq, Eq)]
pub(crate) struct PanelWanted(pub bool);

/// A member's mark as one viewer sees it (server only: whose mark it is).
#[derive(Component, Debug, Clone, PartialEq, Eq)]
pub(crate) struct PartyMark {
    pub member: CharacterId,
}

/// One playing body: entity, player, character, feet.
struct Playing {
    body: Entity,
    player: PlayerId,
    character: PlayingCharacter,
    feet: Vec3,
}

fn playing_bodies(world: &mut World) -> Vec<Playing> {
    let size = *world.resource::<CharacterSize>();
    let mut query = world.query_filtered::<(Entity, &PlayerId, &PlayingCharacter, &Transform), (
        Without<RetiredEntity>,
        Without<RemovePhysicsBody>,
    )>();
    let mut found: Vec<Playing> = query
        .iter(world)
        .map(|(body, player, character, transform)| Playing {
            body,
            player: *player,
            character: character.clone(),
            feet: size.feet(transform.translation),
        })
        .collect();
    found.sort_by(|a, b| a.character.id.cmp(&b.character.id));
    found
}

/// See the module docs (authoritative machine only).
pub(crate) fn keep_parties(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let playing = playing_bodies(world);
    let ids: Vec<CharacterId> = playing.iter().map(|p| p.character.id.clone()).collect();
    {
        let mut book = world.resource_mut::<PartyBook>();
        book.keep_only(&ids);
        book.tick();
    }
    let book = world.resource::<PartyBook>().clone();
    let names: BTreeMap<CharacterId, String> = playing
        .iter()
        .map(|p| (p.character.id.clone(), p.character.name.clone()))
        .collect();
    // Bodies carry their party.
    for p in &playing {
        let wanted = book
            .party_of(&p.character.id)
            .map(|party| PartyMember { party: party.id });
        let current = world.get::<PartyMember>(p.body).copied();
        match (current, wanted) {
            (a, b) if a == b => {}
            (_, Some(member)) => {
                world.entity_mut(p.body).insert(member);
            }
            (Some(_), None) => {
                world.entity_mut(p.body).remove::<PartyMember>();
            }
            (None, None) => {}
        }
    }
    keep_views(world, &playing, &book, &names);
    keep_marks(world, &playing, &book);
}

/// Every playing character's view, private to its player; views of characters that stopped go.
fn keep_views(
    world: &mut World,
    playing: &[Playing],
    book: &PartyBook,
    names: &BTreeMap<CharacterId, String>,
) {
    let name_of = |id: &CharacterId| names.get(id).cloned().unwrap_or_else(|| id.0.clone());
    let stale: Vec<Entity> = world
        .query_filtered::<(Entity, &PartyView), (Without<RetiredEntity>, Without<RemoveNetEntity>)>(
        )
        .iter(world)
        .filter(|(_, view)| !playing.iter().any(|p| p.character.id == view.character))
        .map(|(entity, _)| entity)
        .collect();
    for entity in stale {
        world.entity_mut(entity).insert(RemoveNetEntity);
    }
    for p in playing {
        let members: Vec<String> = book
            .party_of(&p.character.id)
            .map(|party| {
                std::iter::once(&party.leader)
                    .chain(party.members.iter().filter(|m| **m != party.leader))
                    .map(name_of)
                    .collect()
            })
            .unwrap_or_default();
        let invited_by = book
            .invite_for(&p.character.id)
            .map(|invite| name_of(&invite.inviter))
            .unwrap_or_default();
        let private = NetPrivateTo {
            client_id: p.player.0,
        };
        match named_entity(world, &party_view_name(&p.character.id)) {
            Some(entity) => {
                let mut view = world
                    .get::<PartyView>(entity)
                    .cloned()
                    .expect("a party view entity");
                if view.members != members || view.invited_by != invited_by {
                    view.members = members;
                    view.invited_by = invited_by;
                    world.entity_mut(entity).insert(view);
                }
                if world.get::<NetPrivateTo>(entity) != Some(&private) {
                    world.entity_mut(entity).insert(private);
                }
            }
            None => {
                world.spawn((
                    Name::new(party_view_name(&p.character.id)),
                    PartyView {
                        character: p.character.id.clone(),
                        members,
                        invited_by,
                        notice: String::new(),
                        notice_serial: 0,
                    },
                    private,
                ));
            }
        }
    }
}

/// The members' marks: one per (viewer, other member) pair, following the member.
fn keep_marks(world: &mut World, playing: &[Playing], book: &PartyBook) {
    let mut wanted: Vec<(String, &Playing, &Playing)> = Vec::new();
    for party in &book.parties {
        for viewer in playing
            .iter()
            .filter(|p| party.members.contains(&p.character.id))
        {
            for member in playing
                .iter()
                .filter(|p| p.character.id != viewer.character.id)
                .filter(|p| party.members.contains(&p.character.id))
            {
                wanted.push((
                    party_mark_name(&viewer.character.id, &member.character.id),
                    viewer,
                    member,
                ));
            }
        }
    }
    let stale: Vec<Entity> = world
        .query_filtered::<(Entity, &Name), (
            With<PartyMark>,
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .filter(|(_, name)| !wanted.iter().any(|(wanted, ..)| wanted == name.as_str()))
        .map(|(entity, _)| entity)
        .collect();
    for entity in stale {
        world.entity_mut(entity).insert(RemoveNetEntity);
    }
    for (name, viewer, member) in wanted {
        let private = NetPrivateTo {
            client_id: viewer.player.0,
        };
        match named_entity(world, &name) {
            Some(entity) => {
                if world.get::<NetPose>(entity).map(|pose| pose.translation) != Some(member.feet) {
                    world.entity_mut(entity).insert(NetPose::at(member.feet));
                }
                if world.get::<NetPrivateTo>(entity) != Some(&private) {
                    world.entity_mut(entity).insert(private);
                }
            }
            None => {
                world.spawn((
                    Name::new(name),
                    NetPose::at(member.feet),
                    Transform::from_translation(member.feet),
                    NetZoneWide,
                    MapMarker {
                        kind: MarkerKind::PartyMember,
                    },
                    PartyMark {
                        member: member.character.id.clone(),
                    },
                    private,
                ));
            }
        }
    }
}

/// The party's HUD line for `view`: the members (leader first, marked), an invitation and the last
/// refusal. Empty: nothing to show. Pure.
pub fn party_line(view: &PartyView) -> String {
    let mut parts: Vec<String> = Vec::new();
    if let Some((leader, rest)) = view.members.split_first() {
        let mut names = vec![format!("{leader} (leader)")];
        names.extend(rest.iter().cloned());
        parts.push(format!("Party: {}", names.join(", ")));
    }
    if !view.invited_by.is_empty() {
        parts.push(format!("{} invites you to a party", view.invited_by));
    }
    if !view.notice.is_empty() {
        parts.push(view.notice.clone());
    }
    parts.join("  |  ")
}

/// Every frame: the panel (asked for, or an invitation waiting) and the HUD line (a refusal shows
/// for [`crate::PartyConfig::notice_seconds`]).
pub(crate) fn show_party(world: &mut World, mut notice_since: Local<Option<(u32, f32)>>) {
    let now = world.resource::<Time<Real>>().elapsed_secs();
    let seconds = world.resource::<crate::PartyConfig>().notice_seconds;
    let mut view = own_view(world);
    if let Some(view) = view.as_mut() {
        if notice_since.is_none_or(|(serial, _)| serial != view.notice_serial) {
            *notice_since = Some((view.notice_serial, now));
        }
        if notice_since.is_some_and(|(_, since)| now - since >= seconds) {
            view.notice.clear();
        }
    }
    let wanted = world.resource::<PanelWanted>().0;
    // The panel steps aside while item windows are open (with a trade or shop panel above the
    // readouts the windows no longer fit); an invitation waits for them to close.
    let windows_open = world
        .get_resource::<retreat_engine_api::UiGrids>()
        .is_some_and(|grids| grids.views().next().is_some());
    let visible = !windows_open
        && view
            .as_ref()
            .is_some_and(|view| wanted || !view.invited_by.is_empty());
    if world.resource::<UiPanels>().is_visible(PANEL) != visible {
        world
            .resource_mut::<UiPanels>()
            .set_visible(PANEL, visible)
            .expect("registered");
    }
    // Only the buttons that do something now: answer an invitation, leave a party.
    let invited = view
        .as_ref()
        .is_some_and(|view| !view.invited_by.is_empty());
    let in_party = view.as_ref().is_some_and(|view| !view.members.is_empty());
    let mut panels = world.resource_mut::<UiPanels>();
    for (entry, show) in [
        ("accept", invited),
        ("decline", invited),
        ("leave", in_party),
    ] {
        let shown = panels
            .visible_entries(PANEL)
            .iter()
            .any(|visible| visible.id == entry);
        if shown != show {
            if show {
                panels.show_entry(PANEL, entry).expect("registered");
            } else {
                panels.hide_entry(PANEL, entry).expect("registered");
            }
        }
    }
    // The line steps aside while item windows are open (they reach the bottom of the view).
    let windows_open = world
        .get_resource::<retreat_engine_api::UiGrids>()
        .is_some_and(|grids| grids.views().next().is_some());
    let line = match &view {
        Some(view) if !windows_open => party_line(view),
        _ => String::new(),
    };
    let mut hud = world.resource_mut::<UiHud>();
    if !hud.has_text(PARTY_WIDGET, &line) {
        hud.set_text(PARTY_WIDGET, line.clone())
            .expect("registered");
        hud.set_style(
            PARTY_WIDGET,
            HudStyle {
                color: Color::srgb(1.0, 0.85, 0.2),
                panel: Some(Color::srgba(0.0, 0.0, 0.0, 0.55)),
            },
        )
        .expect("registered");
    }
    let shown = !line.is_empty();
    if hud.widget(PARTY_WIDGET).is_some_and(|w| w.visible) != shown {
        hud.set_visible(PARTY_WIDGET, shown).expect("registered");
    }
}
