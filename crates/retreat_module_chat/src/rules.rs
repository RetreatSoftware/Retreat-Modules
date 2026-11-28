//! The chat's pure rules (tested in `tests/chat`): what a typed line means, who hears local
//! speech, the rate limit, how a line reads and how lines wrap into HUD rows.

use bevy::prelude::*;
use serde::{Deserialize, Serialize};

/// Where a line goes.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum ChatChannel {
    /// Everyone playing in this world.
    World,
    /// Those near the speaker in the speaker's area.
    Local,
    /// The speaker's party.
    Party,
    /// One player, by name.
    Whisper,
    /// The game telling this player something (a refusal).
    System,
}

/// One line in a player's chat log.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct ChatLine {
    /// Grows with every line of this log (a script can tell lines apart).
    pub serial: u32,
    pub channel: ChatChannel,
    /// The speaker; for a whisper this player sent, the one it went to; empty for the system.
    pub name: String,
    pub text: String,
    /// A whisper this player sent (shown "To Bob").
    pub outgoing: bool,
}

/// How a line reads: `[World] Ada: hi`, `[From Ada] hi`, `[To Bob] hi`, `[System] ...`.
pub fn line_text(line: &ChatLine) -> String {
    match line.channel {
        ChatChannel::World => format!("[World] {}: {}", line.name, line.text),
        ChatChannel::Local => format!("[Local] {}: {}", line.name, line.text),
        ChatChannel::Party => format!("[Party] {}: {}", line.name, line.text),
        ChatChannel::Whisper if line.outgoing => format!("[To {}] {}", line.name, line.text),
        ChatChannel::Whisper => format!("[From {}] {}", line.name, line.text),
        ChatChannel::System => format!("[System] {}", line.text),
    }
}

/// The color of a channel's lines.
pub fn channel_color(channel: ChatChannel) -> Color {
    match channel {
        ChatChannel::World => Color::srgb(0.95, 0.95, 0.95),
        ChatChannel::Local => Color::srgb(0.75, 0.9, 1.0),
        ChatChannel::Party => Color::srgb(0.55, 0.95, 0.55),
        ChatChannel::Whisper => Color::srgb(1.0, 0.6, 0.95),
        ChatChannel::System => Color::srgb(1.0, 0.85, 0.35),
    }
}

/// What a line typed into the chat field asks for.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Said {
    /// To a channel (world, local or party).
    To(ChatChannel, String),
    /// A whisper to the named player.
    Whisper(String, String),
}

/// Reads a typed line: `/w <name> <text>` (or `/whisper`) whispers, `/p` (`/party`) speaks to the
/// party, `/l` (`/local`) nearby, `/world` (`/g`) to the world; anything else goes to the world.
pub fn parse_said(line: &str) -> Result<Said, String> {
    let line = line.trim();
    if line.is_empty() {
        return Err("say something".to_string());
    }
    if !line.starts_with('/') {
        return Ok(Said::To(ChatChannel::World, line.to_string()));
    }
    let (word, rest) = line.split_once(' ').unwrap_or((line, ""));
    let rest = rest.trim();
    let channel = match word.to_lowercase().as_str() {
        "/w" | "/whisper" => {
            let (name, text) = rest.split_once(' ').unwrap_or((rest, ""));
            let text = text.trim();
            if name.is_empty() || text.is_empty() {
                return Err("whisper as /w <name> <text>".to_string());
            }
            return Ok(Said::Whisper(name.to_string(), text.to_string()));
        }
        "/p" | "/party" => ChatChannel::Party,
        "/l" | "/local" => ChatChannel::Local,
        "/world" | "/g" => ChatChannel::World,
        other => {
            return Err(format!(
                "unknown channel {other} (use /w <name>, /p, /l or /world)"
            ));
        }
    };
    if rest.is_empty() {
        return Err("say something".to_string());
    }
    Ok(Said::To(channel, rest.to_string()))
}

/// Whether a listener at `listener` (in area `listener_area`) hears local speech from `speaker`
/// (in `speaker_area`) within `radius` metres (horizontal distance, same area only).
pub fn hears_local(
    speaker_area: Option<&str>,
    speaker: Vec3,
    listener_area: Option<&str>,
    listener: Vec3,
    radius: f32,
) -> bool {
    speaker_area == listener_area && speaker.xz().distance(listener.xz()) <= radius
}

/// Whether one more line may be sent at tick `now` when lines were sent at `sent` ticks: at most
/// `max` lines in the last `window` ticks.
pub fn rate_allows(sent: &[u64], now: u64, window: u64, max: usize) -> bool {
    sent.iter()
        .filter(|tick| now.saturating_sub(**tick) < window)
        .count()
        < max
}

/// Cuts `text` into rows of at most `width` characters, at spaces where it can.
pub fn wrap(text: &str, width: usize) -> Vec<String> {
    let width = width.max(1);
    let mut rows: Vec<String> = Vec::new();
    let mut row = String::new();
    for word in text.split(' ') {
        let mut word: Vec<char> = word.chars().collect();
        loop {
            let used = row.chars().count();
            let gap = usize::from(used > 0);
            if used + gap + word.len() <= width {
                if gap == 1 {
                    row.push(' ');
                }
                row.extend(word.iter());
                break;
            }
            if used > 0 {
                rows.push(std::mem::take(&mut row));
                continue;
            }
            // A word longer than a row is cut.
            let rest = word.split_off(width);
            rows.push(word.iter().collect());
            word = rest;
        }
    }
    if !row.is_empty() || rows.is_empty() {
        rows.push(row);
    }
    rows
}

/// The last `rows` HUD rows of `lines` (each wrapped to `width` characters), oldest first, each with
/// its channel.
pub fn shown_rows(lines: &[ChatLine], width: usize, rows: usize) -> Vec<(String, ChatChannel)> {
    let all: Vec<(String, ChatChannel)> = lines
        .iter()
        .flat_map(|line| {
            wrap(&line_text(line), width)
                .into_iter()
                .map(move |row| (row, line.channel))
        })
        .collect();
    let skip = all.len().saturating_sub(rows);
    all.into_iter().skip(skip).collect()
}
