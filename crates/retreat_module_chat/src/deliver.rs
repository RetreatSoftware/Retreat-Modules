//! `chat.*` requests, delivering lines into logs, keeping the logs and showing this machine's log.

use std::collections::BTreeMap;

use bevy::prelude::*;
use retreat_engine_api::{
    CommandArgs, CommandError, CommandOutcome, CommandResult, HudStyle, NetLocalClient,
    NetPrivateTo, RemoveNetEntity, RemovePhysicsBody, RetiredEntity, UiGrids, UiHud, UiPanels,
};
use retreat_gameplay_api::{
    CharacterId, CharacterSize, InArea, PartyMember, PlayerId, PlayingCharacter, SoloPlayer, actor,
    is_authority, local_player_id, named_entity, playing_body, refused, route_request,
    ticks_from_seconds,
};

use crate::rules::{ChatChannel, ChatLine, Said, hears_local, line_text, parse_said, rate_allows};
use crate::{ChatConfig, ChatLog, PANEL, chat_log_name, chat_row_widget, shown_rows};

/// When each character last spoke, in server ticks (server only, not simulation state).
#[derive(Resource, Debug, Default)]
pub(crate) struct ChatRates {
    pub clock: u64,
    pub sent: BTreeMap<CharacterId, Vec<u64>>,
}

/// A playing body: its player, character, area and feet, and party.
struct Listener {
    player: PlayerId,
    character: PlayingCharacter,
    area: Option<String>,
    feet: Vec3,
    party: Option<PartyMember>,
}

fn listeners(world: &mut World) -> Vec<Listener> {
    let size = *world.resource::<CharacterSize>();
    let mut query = world.query_filtered::<(
        &PlayerId,
        &PlayingCharacter,
        &Transform,
        Option<&InArea>,
        Option<&PartyMember>,
    ), (Without<RetiredEntity>, Without<RemovePhysicsBody>)>();
    let mut found: Vec<Listener> = query
        .iter(world)
        .map(|(player, character, transform, area, party)| Listener {
            player: *player,
            character: character.clone(),
            area: area.map(|area| area.0.0.clone()),
            feet: size.feet(transform.translation),
            party: party.copied(),
        })
        .collect();
    found.sort_by(|a, b| a.character.id.cmp(&b.character.id));
    found
}

/// The log entity of `listener` (made when missing), private to its player.
fn log_of(world: &mut World, character: &CharacterId, player: PlayerId) -> Entity {
    let private = NetPrivateTo {
        client_id: player.0,
    };
    match named_entity(world, &chat_log_name(character)) {
        Some(entity) => {
            if world.get::<NetPrivateTo>(entity) != Some(&private) {
                world.entity_mut(entity).insert(private);
            }
            entity
        }
        None => world
            .spawn((
                Name::new(chat_log_name(character)),
                ChatLog {
                    character: character.clone(),
                    lines: Vec::new(),
                    next_serial: 1,
                },
                private,
            ))
            .id(),
    }
}

/// Adds a line to a character's log (keeping the newest `log_lines`).
fn add_line(
    world: &mut World,
    character: &CharacterId,
    player: PlayerId,
    channel: ChatChannel,
    name: &str,
    text: &str,
    outgoing: bool,
) {
    let keep = world.resource::<ChatConfig>().log_lines.max(1);
    let entity = log_of(world, character, player);
    let mut log = world.get::<ChatLog>(entity).cloned().expect("a chat log");
    log.lines.push(ChatLine {
        serial: log.next_serial,
        channel,
        name: name.to_string(),
        text: text.to_string(),
        outgoing,
    });
    log.next_serial += 1;
    let extra = log.lines.len().saturating_sub(keep);
    log.lines.drain(..extra);
    world.entity_mut(entity).insert(log);
}

/// Decides one request of `speaker` (authoritative machine). Refusals become `[System]` lines.
fn speak(world: &mut World, args: &CommandArgs, said: Result<Said, String>) -> CommandResult {
    let player = actor(world, args)?;
    let Some((_, speaker)) = playing_body(world, player) else {
        return refused(world, args, "you are not playing a character");
    };
    if let Err(why) = deliver(world, player, &speaker, said) {
        add_line(
            world,
            &speaker.id,
            player,
            ChatChannel::System,
            "",
            &why,
            false,
        );
    }
    Ok(CommandOutcome::Continue)
}

fn deliver(
    world: &mut World,
    player: PlayerId,
    speaker: &PlayingCharacter,
    said: Result<Said, String>,
) -> Result<(), String> {
    let said = said?;
    let config = world.resource::<ChatConfig>().clone();
    let text = match &said {
        Said::To(_, text) | Said::Whisper(_, text) => text.clone(),
    };
    if text.chars().count() > config.max_chars {
        return Err(format!(
            "a line holds at most {} characters",
            config.max_chars
        ));
    }
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let window = u64::from(ticks_from_seconds(config.window_seconds, timestep).max(1));
    {
        let mut rates = world.resource_mut::<ChatRates>();
        let now = rates.clock;
        let sent = rates.sent.entry(speaker.id.clone()).or_default();
        sent.retain(|tick| now.saturating_sub(*tick) < window);
        if !rate_allows(sent, now, window, config.max_lines) {
            return Err("you are sending too fast; wait a moment".to_string());
        }
        sent.push(now);
    }
    let everyone = listeners(world);
    let me = everyone
        .iter()
        .find(|listener| listener.character.id == speaker.id)
        .ok_or("you are not playing a character")?;
    let recipients: Vec<(CharacterId, PlayerId)> = match &said {
        Said::To(ChatChannel::World, _) => everyone
            .iter()
            .map(|l| (l.character.id.clone(), l.player))
            .collect(),
        Said::To(ChatChannel::Local, _) => everyone
            .iter()
            .filter(|l| {
                hears_local(
                    me.area.as_deref(),
                    me.feet,
                    l.area.as_deref(),
                    l.feet,
                    config.local_radius,
                )
            })
            .map(|l| (l.character.id.clone(), l.player))
            .collect(),
        Said::To(ChatChannel::Party, _) => {
            let party = me.party.ok_or("you are not in a party")?;
            everyone
                .iter()
                .filter(|l| l.party == Some(party))
                .map(|l| (l.character.id.clone(), l.player))
                .collect()
        }
        Said::To(_, _) => return Err("that is not a channel".to_string()),
        Said::Whisper(name, text) => {
            let target = everyone
                .iter()
                .find(|l| l.character.name.eq_ignore_ascii_case(name))
                .ok_or_else(|| format!("nobody called {name} is playing"))?;
            let (target_id, target_player, target_name) = (
                target.character.id.clone(),
                target.player,
                target.character.name.clone(),
            );
            add_line(
                world,
                &target_id,
                target_player,
                ChatChannel::Whisper,
                &speaker.name,
                text,
                false,
            );
            add_line(
                world,
                &speaker.id,
                player,
                ChatChannel::Whisper,
                &target_name,
                text,
                true,
            );
            return Ok(());
        }
    };
    let Said::To(channel, _) = said else {
        unreachable!("whispers returned above");
    };
    for (character, to) in recipients {
        add_line(world, &character, to, channel, &speaker.name, &text, false);
    }
    Ok(())
}

/// Routes a channel request: sends `line` to the server from a client, decides it here otherwise.
fn request(
    world: &mut World,
    args: &CommandArgs,
    line: String,
    said: Result<Said, String>,
) -> CommandResult {
    if !route_request(world, line) {
        return Ok(CommandOutcome::Continue);
    }
    speak(world, args, said)
}

fn text_of(args: &CommandArgs, from: usize) -> Result<String, CommandError> {
    let text = args.rest(from).join(" ");
    if text.is_empty() {
        return Err(args.failure("expected the text to say"));
    }
    Ok(text)
}

/// `chat.say <text...>`: the chat field.
pub(crate) fn say_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let text = text_of(args, 0)?;
    request(world, args, format!("chat.say {text}"), parse_said(&text))
}

/// `chat.world <text...>`.
pub(crate) fn world_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let text = text_of(args, 0)?;
    let said = Ok(Said::To(ChatChannel::World, text.clone()));
    request(world, args, format!("chat.world {text}"), said)
}

/// `chat.local <text...>`.
pub(crate) fn local_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let text = text_of(args, 0)?;
    let said = Ok(Said::To(ChatChannel::Local, text.clone()));
    request(world, args, format!("chat.local {text}"), said)
}

/// `chat.party <text...>`.
pub(crate) fn party_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let text = text_of(args, 0)?;
    let said = Ok(Said::To(ChatChannel::Party, text.clone()));
    request(world, args, format!("chat.party {text}"), said)
}

/// `chat.whisper <name> <text...>`.
pub(crate) fn whisper_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    let name: String = args.parse(0, "name")?;
    let text = text_of(args, 1)?;
    let said = Ok(Said::Whisper(name.clone(), text.clone()));
    request(world, args, format!("chat.whisper {name} {text}"), said)
}

/// Every tick where the game is decided: the clock of the rate limit counts, and logs of characters
/// that stopped playing go (a log is made when its first line arrives).
pub(crate) fn keep_logs(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    world.resource_mut::<ChatRates>().clock += 1;
    let playing: Vec<CharacterId> = listeners(world)
        .into_iter()
        .map(|listener| listener.character.id)
        .collect();
    let stale: Vec<Entity> = world
        .query_filtered::<(Entity, &ChatLog), (Without<RetiredEntity>, Without<RemoveNetEntity>)>()
        .iter(world)
        .filter(|(_, log)| !playing.contains(&log.character))
        .map(|(entity, _)| entity)
        .collect();
    for entity in stale {
        world.entity_mut(entity).insert(RemoveNetEntity);
    }
}

/// This machine's player's log.
fn own_log(world: &mut World) -> Option<Option<ChatLog>> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (_, playing) = playing_body(world, player)?;
    let log = named_entity(world, &chat_log_name(&playing.id))
        .and_then(|entity| world.get::<ChatLog>(entity).cloned());
    Some(log)
}

/// Every frame: the chat field while playing, and the newest lines as HUD rows.
pub(crate) fn show_chat(world: &mut World) {
    let log = own_log(world);
    let playing = log.is_some();
    if world.resource::<UiPanels>().is_visible(PANEL) != playing {
        world
            .resource_mut::<UiPanels>()
            .set_visible(PANEL, playing)
            .expect("registered");
    }
    let config = world.resource::<ChatConfig>().clone();
    let windows_open = world
        .get_resource::<UiGrids>()
        .is_some_and(|grids| grids.views().next().is_some());
    let lines = if windows_open {
        Vec::new()
    } else {
        log.flatten().map(|log| log.lines).unwrap_or_default()
    };
    let rows = shown_rows(&lines, config.row_chars(), config.shown_rows);
    // Row 1 is the lowest: it holds the newest line.
    let mut hud = world.resource_mut::<UiHud>();
    for n in 1..=config.shown_rows {
        let id = chat_row_widget(n);
        let row = rows.len().checked_sub(n).and_then(|index| rows.get(index));
        let visible = row.is_some();
        if let Some((text, channel)) = row {
            if !hud.has_text(&id, text) {
                hud.set_text(&id, text.clone()).expect("registered");
            }
            let style = HudStyle {
                color: crate::channel_color(*channel),
                panel: Some(Color::srgba(0.0, 0.0, 0.0, 0.45)),
            };
            if !hud.has_style(&id, style) {
                hud.set_style(&id, style).expect("registered");
            }
        }
        if hud.widget(&id).is_some_and(|state| state.visible) != visible {
            hud.set_visible(&id, visible).expect("registered");
        }
    }
}

fn lines_or_fail(world: &mut World, args: &CommandArgs) -> Result<Vec<ChatLine>, CommandError> {
    match own_log(world) {
        None => Err(args.failure("this machine's player is not playing")),
        Some(log) => Ok(log.map(|log| log.lines).unwrap_or_default()),
    }
}

/// `assert.chat_line <text...>`: a line of this machine's log reads exactly `text`.
pub(crate) fn assert_line(world: &mut World, args: &CommandArgs) -> CommandResult {
    let expected = text_of(args, 0)?;
    let lines = lines_or_fail(world, args)?;
    if lines.iter().any(|line| line_text(line) == expected) {
        return Ok(CommandOutcome::Continue);
    }
    let shown: Vec<String> = lines.iter().map(line_text).collect();
    Err(args.failure(format!(
        "no chat line `{expected}`; the log is [{}]",
        shown.join(" | ")
    )))
}

/// `assert.chat_no_line <text...>`: no line of this machine's log contains `text`.
pub(crate) fn assert_no_line(world: &mut World, args: &CommandArgs) -> CommandResult {
    let unexpected = text_of(args, 0)?;
    let lines = lines_or_fail(world, args)?;
    match lines
        .iter()
        .map(line_text)
        .find(|line| line.contains(&unexpected))
    {
        Some(line) => Err(args.failure(format!("the chat line `{line}` contains `{unexpected}`"))),
        None => Ok(CommandOutcome::Continue),
    }
}
