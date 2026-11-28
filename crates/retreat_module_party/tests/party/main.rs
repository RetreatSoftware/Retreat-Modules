//! Parties with only Bevy and the contract crates: the party rules (pure), and the module on a
//! server: invitations by name, members carrying `PartyMember`, each member's private view and the
//! private, zone-wide minimap marks of the other members, leaving, kicking and logging out.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetCommandSender, NetPose, NetPrivateTo, NetZoneWide, RemoveNetEntity,
    RetiredEntity, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_party::*;

fn id(name: &str) -> CharacterId {
    CharacterId(name.to_string())
}

// ---- The pure party book ----

#[test]
fn an_accepted_invitation_makes_a_party_led_by_the_inviter() {
    let mut book = PartyBook::default();
    book.invite(&id("ada-1"), &id("bob-1"), 4, 100).unwrap();
    assert_eq!(book.invite_for(&id("bob-1")).unwrap().inviter, id("ada-1"));
    let party = book.accept(&id("bob-1"), 4).unwrap();
    let found = book.party_of(&id("ada-1")).unwrap();
    assert_eq!(found.id, party);
    assert_eq!(found.leader, id("ada-1"));
    assert_eq!(found.members, vec![id("ada-1"), id("bob-1")]);
    assert!(book.invite_for(&id("bob-1")).is_none());
}

#[test]
fn only_the_leader_invites_and_a_full_party_takes_nobody() {
    let mut book = PartyBook::default();
    book.invite(&id("ada-1"), &id("bob-1"), 2, 100).unwrap();
    book.accept(&id("bob-1"), 2).unwrap();
    assert_eq!(
        book.invite(&id("bob-1"), &id("cid-1"), 2, 100),
        Err("only the party's leader invites".to_string())
    );
    assert_eq!(
        book.invite(&id("ada-1"), &id("cid-1"), 2, 100),
        Err("the party is full (2)".to_string())
    );
    assert_eq!(
        book.invite(&id("ada-1"), &id("ada-1"), 2, 100),
        Err("you cannot invite yourself".to_string())
    );
    assert_eq!(
        book.invite(&id("cid-1"), &id("bob-1"), 4, 100),
        Err("they are already in a party".to_string())
    );
}

#[test]
fn a_leader_who_leaves_hands_the_lead_on_and_a_party_of_one_ends() {
    let mut book = PartyBook::default();
    book.invite(&id("ada-1"), &id("bob-1"), 4, 100).unwrap();
    book.accept(&id("bob-1"), 4).unwrap();
    book.invite(&id("ada-1"), &id("cid-1"), 4, 100).unwrap();
    book.accept(&id("cid-1"), 4).unwrap();
    book.leave(&id("ada-1")).unwrap();
    let party = book.party_of(&id("bob-1")).unwrap();
    assert_eq!(party.leader, id("bob-1"));
    assert_eq!(party.members, vec![id("bob-1"), id("cid-1")]);
    book.kick(&id("bob-1"), &id("cid-1")).unwrap();
    assert!(book.parties.is_empty(), "one member left: the party ended");
    assert_eq!(
        book.leave(&id("bob-1")),
        Err("you are not in a party".to_string())
    );
}

#[test]
fn only_the_leader_kicks() {
    let mut book = PartyBook::default();
    book.invite(&id("ada-1"), &id("bob-1"), 4, 100).unwrap();
    book.accept(&id("bob-1"), 4).unwrap();
    assert_eq!(
        book.kick(&id("bob-1"), &id("ada-1")),
        Err("only the party's leader removes members".to_string())
    );
    assert_eq!(
        book.kick(&id("ada-1"), &id("ada-1")),
        Err("leave the party instead".to_string())
    );
}

#[test]
fn invitations_expire_and_leave_with_their_characters() {
    let mut book = PartyBook::default();
    book.invite(&id("ada-1"), &id("bob-1"), 4, 2).unwrap();
    book.tick();
    assert!(book.invite_for(&id("bob-1")).is_some());
    book.tick();
    assert!(book.invite_for(&id("bob-1")).is_none(), "expired");
    assert_eq!(
        book.accept(&id("bob-1"), 4),
        Err("you have no invitation".to_string())
    );
    book.invite(&id("ada-1"), &id("bob-1"), 4, 100).unwrap();
    book.keep_only(&[id("bob-1")]);
    assert!(
        book.invite_for(&id("bob-1")).is_none(),
        "the inviter stopped playing"
    );
}

#[test]
fn a_character_that_stops_playing_leaves_its_party() {
    let mut book = PartyBook::default();
    book.invite(&id("ada-1"), &id("bob-1"), 4, 100).unwrap();
    book.accept(&id("bob-1"), 4).unwrap();
    book.keep_only(&[id("bob-1")]);
    assert!(book.party_of(&id("bob-1")).is_none(), "a party of one ends");
}

// ---- The module on a server ----

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .add_plugins(PartyModulePlugin);
    app
}

/// A playing body of character `<name>-1` (account `<name>`) for player `player` at `x`.
fn player(app: &mut App, player: u32, name: &str, x: f32) -> Entity {
    let character = PlayingCharacter {
        id: CharacterId(format!("{}-1", name.to_lowercase())),
        name: name.to_string(),
        account: AccountId(name.to_lowercase()),
    };
    app.world_mut()
        .spawn((
            Name::new(format!("character_{}_1", character.id.0)),
            PlayerId(player),
            character,
            Transform::from_xyz(x, 0.9, 0.0),
        ))
        .id()
}

/// Runs `line` as sent by `player` (a request a client's button or field sends), then a tick.
fn send(app: &mut App, player: u32, line: &str) {
    app.world_mut()
        .insert_resource(NetCommandSender(Some(player)));
    run_command_line(app.world_mut(), line).unwrap();
    app.world_mut().insert_resource(NetCommandSender(None));
    tick(app);
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn view(app: &mut App, character: &str) -> PartyView {
    let world = app.world_mut();
    let entity = named_entity(world, &party_view_name(&id(character))).expect("a party view");
    world.get::<PartyView>(entity).unwrap().clone()
}

/// Every live mark: (name, member's feet, the client it goes to, zone-wide).
fn marks(app: &mut App) -> Vec<(String, Vec3, u32, bool)> {
    let world = app.world_mut();
    let mut found: Vec<(String, Vec3, u32, bool)> = world
        .query_filtered::<(&Name, &MapMarker, &NetPose, &NetPrivateTo, Has<NetZoneWide>), (
            Without<RetiredEntity>,
            Without<RemoveNetEntity>,
        )>()
        .iter(world)
        .filter(|(_, marker, ..)| marker.kind == MarkerKind::PartyMember)
        .map(|(name, _, pose, private, wide)| {
            (name.to_string(), pose.translation, private.client_id, wide)
        })
        .collect();
    found.sort_by(|a, b| a.0.cmp(&b.0));
    found
}

#[test]
fn members_share_a_party_see_each_other_privately_and_leave_together() {
    let mut app = app();
    let ada = player(&mut app, 0, "Ada", 0.0);
    let bob = player(&mut app, 1, "Bob", 20.0);
    tick(&mut app);
    send(&mut app, 0, "party.invite bob");
    assert_eq!(view(&mut app, "bob-1").invited_by, "Ada");
    assert!(
        app.world().get::<PartyMember>(ada).is_none(),
        "no party before an answer"
    );
    send(&mut app, 1, "party.accept");
    let party = app.world().get::<PartyMember>(ada).copied();
    assert!(party.is_some());
    assert_eq!(app.world().get::<PartyMember>(bob).copied(), party);
    assert_eq!(view(&mut app, "ada-1").members, vec!["Ada", "Bob"]);
    assert_eq!(view(&mut app, "bob-1").members, vec!["Ada", "Bob"]);
    assert_eq!(view(&mut app, "bob-1").invited_by, "");
    // Each sees the other's mark, at the other's feet, sent only to itself, whatever the distance.
    let feet = |x: f32| Vec3::new(x, 0.9 - CharacterSize::default().height / 2.0, 0.0);
    assert_eq!(
        marks(&mut app),
        vec![
            ("party_mark_ada-1_bob-1".to_string(), feet(20.0), 0, true),
            ("party_mark_bob-1_ada-1".to_string(), feet(0.0), 1, true),
        ]
    );
    // The mark follows the member.
    app.world_mut()
        .entity_mut(bob)
        .insert(Transform::from_xyz(30.0, 0.9, 5.0));
    tick(&mut app);
    assert_eq!(marks(&mut app)[0].1, Vec3::new(30.0, feet(0.0).y, 5.0));
    send(&mut app, 1, "party.leave");
    assert!(app.world().get::<PartyMember>(ada).is_none());
    assert!(app.world().get::<PartyMember>(bob).is_none());
    assert!(marks(&mut app).is_empty());
    assert!(view(&mut app, "ada-1").members.is_empty());
}

#[test]
fn a_refused_request_is_the_players_notice_not_an_error() {
    let mut app = app();
    player(&mut app, 0, "Ada", 0.0);
    player(&mut app, 1, "Bob", 1.0);
    tick(&mut app);
    send(&mut app, 0, "party.invite nobodyhere");
    assert_eq!(
        view(&mut app, "ada-1").notice,
        "nobody called nobodyhere is playing"
    );
    send(&mut app, 1, "party.accept");
    assert_eq!(view(&mut app, "bob-1").notice, "you have no invitation");
    let serial = view(&mut app, "ada-1").notice_serial;
    send(&mut app, 0, "party.invite nobodyhere");
    assert_eq!(
        view(&mut app, "ada-1").notice_serial,
        serial + 1,
        "the same refusal again is a new notice"
    );
    send(&mut app, 0, "party.invite Bob");
    assert_eq!(
        view(&mut app, "ada-1").notice,
        "",
        "a request that worked clears it"
    );
}

#[test]
fn the_leader_kicks_and_a_logout_leaves_the_party() {
    let mut app = app();
    player(&mut app, 0, "Ada", 0.0);
    let bob = player(&mut app, 1, "Bob", 1.0);
    let cid = player(&mut app, 2, "Cid", 2.0);
    tick(&mut app);
    send(&mut app, 0, "party.invite Bob");
    send(&mut app, 1, "party.accept");
    send(&mut app, 0, "party.invite Cid");
    send(&mut app, 2, "party.accept");
    assert_eq!(view(&mut app, "cid-1").members, vec!["Ada", "Bob", "Cid"]);
    assert_eq!(marks(&mut app).len(), 6, "every member sees the two others");
    send(&mut app, 1, "party.kick Cid");
    assert_eq!(
        view(&mut app, "bob-1").notice,
        "only the party's leader removes members"
    );
    send(&mut app, 0, "party.kick Cid");
    assert!(app.world().get::<PartyMember>(cid).is_none());
    // Bob logs out: his body goes, he leaves, and a party of one ends.
    app.world_mut().entity_mut(bob).despawn();
    tick(&mut app);
    assert!(view(&mut app, "ada-1").members.is_empty());
    assert!(marks(&mut app).is_empty());
}

#[test]
fn a_full_party_refuses_and_an_invitation_expires() {
    let mut app = app();
    app.insert_resource(PartyConfig {
        max_members: 2,
        invite_seconds: 0.25,
        ..PartyConfig::default()
    });
    player(&mut app, 0, "Ada", 0.0);
    player(&mut app, 1, "Bob", 1.0);
    player(&mut app, 2, "Cid", 2.0);
    tick(&mut app);
    send(&mut app, 0, "party.invite Cid");
    for _ in 0..20 {
        tick(&mut app);
    }
    assert_eq!(
        view(&mut app, "cid-1").invited_by,
        "",
        "expired after 0.25 s"
    );
    send(&mut app, 0, "party.invite Bob");
    send(&mut app, 1, "party.accept");
    send(&mut app, 0, "party.invite Cid");
    assert_eq!(view(&mut app, "ada-1").notice, "the party is full (2)");
}

#[test]
fn the_hud_line_names_the_leader_and_an_invitation() {
    let line = party_line(&PartyView {
        character: id("bob-1"),
        members: vec!["Ada".to_string(), "Bob".to_string()],
        invited_by: String::new(),
        notice: String::new(),
        notice_serial: 0,
    });
    assert_eq!(line, "Party: Ada (leader), Bob");
    let invited = party_line(&PartyView {
        character: id("cid-1"),
        members: Vec::new(),
        invited_by: "Ada".to_string(),
        notice: String::new(),
        notice_serial: 0,
    });
    assert_eq!(invited, "Ada invites you to a party");
}
