//! Chat with only Bevy and the contract crates: the pure rules (typed lines, local hearing, the
//! rate limit, wrapping) and the module on a server: who receives each channel, whispers reaching
//! only the two players, logs private to their players, refusals as system lines.

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetCommandSender, NetPrivateTo, SimulationRng, run_command_line,
};
use retreat_gameplay_api::*;
use retreat_module_chat::*;

// ---- Pure rules ----

#[test]
fn a_typed_line_names_its_channel_with_a_slash_word() {
    assert_eq!(
        parse_said("hello all"),
        Ok(Said::To(ChatChannel::World, "hello all".to_string()))
    );
    assert_eq!(
        parse_said("/p  ready?"),
        Ok(Said::To(ChatChannel::Party, "ready?".to_string()))
    );
    assert_eq!(
        parse_said("/l here"),
        Ok(Said::To(ChatChannel::Local, "here".to_string()))
    );
    assert_eq!(
        parse_said("/world hi"),
        Ok(Said::To(ChatChannel::World, "hi".to_string()))
    );
    assert_eq!(
        parse_said("/w Bob meet me"),
        Ok(Said::Whisper("Bob".to_string(), "meet me".to_string()))
    );
    assert_eq!(
        parse_said("/w Bob"),
        Err("whisper as /w <name> <text>".to_string())
    );
    assert_eq!(parse_said("/p"), Err("say something".to_string()));
    assert!(
        parse_said("/x hi")
            .unwrap_err()
            .starts_with("unknown channel /x")
    );
}

#[test]
fn local_speech_carries_only_near_and_in_the_same_area() {
    let here = Vec3::new(0.0, 0.0, 0.0);
    assert!(hears_local(
        Some("city"),
        here,
        Some("city"),
        Vec3::new(29.0, 5.0, 0.0),
        30.0
    ));
    assert!(!hears_local(
        Some("city"),
        here,
        Some("city"),
        Vec3::new(31.0, 0.0, 0.0),
        30.0
    ));
    assert!(!hears_local(
        Some("city"),
        here,
        Some("dungeon"),
        here,
        30.0
    ));
}

#[test]
fn the_rate_limit_counts_lines_in_the_window_only() {
    assert!(rate_allows(&[1, 2], 10, 100, 3));
    assert!(!rate_allows(&[1, 2, 3], 10, 100, 3));
    assert!(
        rate_allows(&[1, 2, 3], 102, 100, 3),
        "the first lines left the window"
    );
}

#[test]
fn lines_wrap_at_spaces_and_show_the_newest_rows() {
    assert_eq!(wrap("one two three", 7), vec!["one two", "three"]);
    assert_eq!(wrap("abcdefghij", 4), vec!["abcd", "efgh", "ij"]);
    let line = |serial, text: &str| ChatLine {
        serial,
        channel: ChatChannel::World,
        name: "Ada".to_string(),
        text: text.to_string(),
        outgoing: false,
    };
    let rows = shown_rows(&[line(1, "old"), line(2, "one two three")], 14, 2);
    assert_eq!(
        rows.iter().map(|(row, _)| row.as_str()).collect::<Vec<_>>(),
        vec!["[World] Ada:", "one two three"]
    );
}

#[test]
fn whispers_read_from_and_to() {
    let mut line = ChatLine {
        serial: 1,
        channel: ChatChannel::Whisper,
        name: "Ada".to_string(),
        text: "hi".to_string(),
        outgoing: false,
    };
    assert_eq!(line_text(&line), "[From Ada] hi");
    line.outgoing = true;
    line.name = "Bob".to_string();
    assert_eq!(line_text(&line), "[To Bob] hi");
}

// ---- The module on a server ----

fn app() -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .add_plugins(ChatModulePlugin);
    app
}

/// A playing body of `<name>-1` for `player` at `x` in `area`.
fn player(app: &mut App, player: u32, name: &str, x: f32, area: &str) -> Entity {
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
            InArea(AreaId(area.to_string())),
        ))
        .id()
}

fn send(app: &mut App, player: u32, line: &str) {
    app.world_mut()
        .insert_resource(NetCommandSender(Some(player)));
    run_command_line(app.world_mut(), line).unwrap();
    app.world_mut().insert_resource(NetCommandSender(None));
    app.world_mut().run_schedule(FixedUpdate);
}

/// The lines of `<name>-1`'s log as they read.
fn log(app: &mut App, name: &str) -> Vec<String> {
    let world = app.world_mut();
    named_entity(world, &chat_log_name(&CharacterId(format!("{name}-1"))))
        .and_then(|entity| world.get::<ChatLog>(entity).cloned())
        .map(|log| log.lines.iter().map(line_text).collect())
        .unwrap_or_default()
}

fn log_client(app: &mut App, name: &str) -> u32 {
    let world = app.world_mut();
    let entity = named_entity(world, &chat_log_name(&CharacterId(format!("{name}-1")))).unwrap();
    world.get::<NetPrivateTo>(entity).unwrap().client_id
}

#[test]
fn each_channel_reaches_its_listeners_only() {
    let mut app = app();
    let ada = player(&mut app, 0, "Ada", 0.0, "city");
    let bob = player(&mut app, 1, "Bob", 10.0, "city");
    player(&mut app, 2, "Cid", 60.0, "city");
    player(&mut app, 3, "Dee", 500.0, "dungeon");
    app.world_mut()
        .entity_mut(ada)
        .insert(PartyMember { party: 1 });
    app.world_mut()
        .entity_mut(bob)
        .insert(PartyMember { party: 1 });
    app.world_mut().run_schedule(FixedUpdate);

    send(&mut app, 0, "chat.say hello world");
    for name in ["ada", "bob", "cid", "dee"] {
        assert!(
            log(&mut app, name).contains(&"[World] Ada: hello world".to_string()),
            "{name}"
        );
    }
    send(&mut app, 0, "chat.say /l anyone near?");
    assert!(log(&mut app, "bob").contains(&"[Local] Ada: anyone near?".to_string()));
    assert!(
        !log(&mut app, "cid")
            .iter()
            .any(|l| l.contains("anyone near")),
        "60 m away"
    );
    assert!(
        !log(&mut app, "dee")
            .iter()
            .any(|l| l.contains("anyone near")),
        "another area"
    );
    send(&mut app, 3, "chat.party alone");
    assert_eq!(
        log(&mut app, "dee").last().unwrap(),
        "[System] you are not in a party"
    );
    send(&mut app, 1, "chat.say /p ready");
    assert!(log(&mut app, "ada").contains(&"[Party] Bob: ready".to_string()));
    assert!(log(&mut app, "bob").contains(&"[Party] Bob: ready".to_string()));
    assert!(!log(&mut app, "cid").iter().any(|l| l.contains("ready")));
    // Every channel works in the dungeon too.
    send(&mut app, 3, "chat.world from below");
    assert!(log(&mut app, "ada").contains(&"[World] Dee: from below".to_string()));
}

#[test]
fn a_whisper_reaches_only_the_two_players_and_logs_are_private() {
    let mut app = app();
    player(&mut app, 0, "Ada", 0.0, "city");
    player(&mut app, 1, "Bob", 10.0, "city");
    player(&mut app, 2, "Cid", 11.0, "city");
    send(&mut app, 0, "chat.say /w bob secret plan");
    assert_eq!(log(&mut app, "bob"), vec!["[From Ada] secret plan"]);
    assert_eq!(log(&mut app, "ada"), vec!["[To Bob] secret plan"]);
    assert!(log(&mut app, "cid").is_empty());
    assert_eq!(log_client(&mut app, "ada"), 0);
    assert_eq!(log_client(&mut app, "bob"), 1);
    send(&mut app, 0, "chat.whisper Nobody hi");
    assert_eq!(
        log(&mut app, "ada").last().unwrap(),
        "[System] nobody called Nobody is playing"
    );
}

#[test]
fn too_many_lines_too_fast_are_refused_until_the_window_passes() {
    let mut app = app();
    app.insert_resource(ChatConfig {
        max_lines: 2,
        window_seconds: 0.5,
        ..ChatConfig::default()
    });
    player(&mut app, 0, "Ada", 0.0, "city");
    send(&mut app, 0, "chat.world one");
    send(&mut app, 0, "chat.world two");
    send(&mut app, 0, "chat.world three");
    assert_eq!(
        log(&mut app, "ada"),
        vec![
            "[World] Ada: one",
            "[World] Ada: two",
            "[System] you are sending too fast; wait a moment"
        ]
    );
    for _ in 0..40 {
        app.world_mut().run_schedule(FixedUpdate);
    }
    send(&mut app, 0, "chat.world four");
    assert_eq!(log(&mut app, "ada").last().unwrap(), "[World] Ada: four");
}

#[test]
fn a_log_keeps_its_newest_lines_and_goes_with_its_character() {
    let mut app = app();
    app.insert_resource(ChatConfig {
        log_lines: 2,
        max_lines: 10,
        ..ChatConfig::default()
    });
    let ada = player(&mut app, 0, "Ada", 0.0, "city");
    for word in ["a", "b", "c"] {
        send(&mut app, 0, &format!("chat.world {word}"));
    }
    assert_eq!(
        log(&mut app, "ada"),
        vec!["[World] Ada: b", "[World] Ada: c"]
    );
    app.world_mut().entity_mut(ada).despawn();
    app.world_mut().run_schedule(FixedUpdate);
    let world = app.world_mut();
    let entity = named_entity(world, &chat_log_name(&CharacterId("ada-1".to_string())));
    assert!(entity.is_none(), "the log leaves with its character");
}

#[test]
fn a_line_longer_than_the_limit_is_refused() {
    let mut app = app();
    app.insert_resource(ChatConfig {
        max_chars: 5,
        ..ChatConfig::default()
    });
    player(&mut app, 0, "Ada", 0.0, "city");
    send(&mut app, 0, "chat.world toolong");
    assert_eq!(
        log(&mut app, "ada"),
        vec!["[System] a line holds at most 5 characters"]
    );
}

// ---- Sounds (crawler phase 6) ----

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

/// Bob (player 1) plays on this machine.
fn app_with_sound(sound: Option<SoundCue>) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(SimulationRng::from_seed(1))
        .insert_resource(Time::<Fixed>::from_hz(64.0))
        .insert_resource(ChatConfig {
            line_sound: sound,
            max_lines: 20,
            ..ChatConfig::default()
        })
        .add_plugins(ChatModulePlugin);
    app.world_mut()
        .insert_resource(SoloPlayer(Some(PlayerId(1))));
    app
}

#[test]
fn a_line_from_someone_else_or_the_system_is_heard_once_and_own_lines_are_silent() {
    let mut app = app_with_sound(Some(SoundCue::new("sounds/chat.wav", 0.5)));
    player(&mut app, 0, "Ada", 0.0, "city");
    player(&mut app, 1, "Bob", 1.0, "city");
    app.world_mut().run_schedule(FixedUpdate);
    // Bob's first line makes his log: it is his own, so it is silent.
    send(&mut app, 1, "chat.world hello");
    assert!(heard(&mut app).is_empty(), "own lines are silent");
    send(&mut app, 0, "chat.world hi Bob");
    assert_eq!(heard(&mut app), [("chat/bob-1/2".to_string(), false)]);
    for _ in 0..10 {
        app.world_mut().run_schedule(FixedUpdate);
    }
    assert!(heard(&mut app).is_empty(), "a line is heard once");
    send(&mut app, 1, "chat.whisper Ada psst");
    assert!(heard(&mut app).is_empty(), "a whisper Bob sent is his own");
    send(&mut app, 0, "chat.whisper Bob psst");
    assert_eq!(heard(&mut app), [("chat/bob-1/4".to_string(), false)]);
    send(&mut app, 1, "chat.party anyone?");
    assert_eq!(
        heard(&mut app),
        [("chat/bob-1/5".to_string(), false)],
        "a [System] line sounds"
    );
}

#[test]
fn the_first_line_of_a_new_log_is_heard() {
    let mut app = app_with_sound(Some(SoundCue::new("sounds/chat.wav", 0.5)));
    player(&mut app, 0, "Ada", 0.0, "city");
    player(&mut app, 1, "Bob", 1.0, "city");
    app.world_mut().run_schedule(FixedUpdate);
    send(&mut app, 0, "chat.world first");
    assert_eq!(heard(&mut app), [("chat/bob-1/1".to_string(), false)]);
}

#[test]
fn lines_are_silent_by_default() {
    let mut app = app_with_sound(None);
    player(&mut app, 0, "Ada", 0.0, "city");
    player(&mut app, 1, "Bob", 1.0, "city");
    app.world_mut().run_schedule(FixedUpdate);
    send(&mut app, 0, "chat.world hi");
    assert_eq!(log(&mut app, "bob"), vec!["[World] Ada: hi"]);
    assert!(heard(&mut app).is_empty());
}

#[test]
#[should_panic(expected = "invalid ChatConfig: line_sound")]
fn a_too_loud_line_names_its_field() {
    let _ = app_with_sound(Some(SoundCue::new("sounds/chat.wav", 99.0)));
}

#[test]
fn after_a_logout_and_login_the_new_log_is_heard_from_its_first_line() {
    let mut app = app_with_sound(Some(SoundCue::new("sounds/chat.wav", 0.5)));
    player(&mut app, 0, "Ada", 0.0, "city");
    let bob = player(&mut app, 1, "Bob", 1.0, "city");
    app.world_mut().run_schedule(FixedUpdate);
    for word in ["one", "two", "three"] {
        send(&mut app, 0, &format!("chat.world {word}"));
    }
    assert_eq!(heard(&mut app).len(), 3);
    // Bob logs out: his log goes. He comes back: a new log, numbered from 1 again.
    app.world_mut().entity_mut(bob).despawn();
    app.world_mut().run_schedule(FixedUpdate);
    player(&mut app, 1, "Bob", 1.0, "city");
    app.world_mut().run_schedule(FixedUpdate);
    send(&mut app, 0, "chat.world welcome back");
    assert_eq!(log(&mut app, "bob"), vec!["[World] Ada: welcome back"]);
    assert_eq!(heard(&mut app), [("chat/bob-1/1".to_string(), false)]);
}
