//! Timed world interactions (the "channel"): the user's reference `Dungeon-Crawler/docs/World_Interactions_Reference.md`
//! (Dark and Darker's interaction flow), crawler portals first.
//!
//! The flow: the player stands in an object's reach, presses the one interaction key (F), a
//! [`Channel`] starts on the body and a progress bar shows; the effect applies only when the
//! channel completes. Any interruption ([`channel_interruption`]) ends it with no effect.
//!
//! | Type | Written by | Read by |
//! |---|---|---|
//! | [`Channel`] (component, shared, on a body) | the module that owns the object (entry portals, extraction portals, world loot, hidden doors) | crawler HUD (the bar), the owning module (counts down, completes, cancels) |
//! | [`ChannelNotice`] (component, shared, on a body) | the module that ends a channel early | crawler HUD (the line under the bar) |
//!
//! The interaction **session** (the channel) is separate from the object's persistent state: a
//! portal that is open stays open while someone channels it. Only the authoritative machine
//! completes or cancels; every machine counts the bar down (like `WayOut`), so it moves smoothly.

use bevy::prelude::*;
use retreat_engine_api::NetState;
use serde::{Deserialize, Serialize};

/// What a channel will do when it completes. One entry per kind of interactable object; add one
/// here when a new object gets a timed interaction.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub enum ChannelAction {
    /// A city portal into a dungeon (`entry_portals`).
    EnterDungeon,
    /// A dungeon entrance back to the city (`entry_portals`).
    LeaveEntrance,
    /// An extraction portal (`extraction_portals`).
    Extract,
    /// A loot pile outside the safe areas: a chest, a monster's drop, a corpse (`world_loot`).
    OpenLoot,
    /// A hidden door: a map wall piece that rolls aside to free a passage (`hidden_doors`).
    OpenDoor,
}

impl ChannelAction {
    /// The text of the bar while it fills (short: it must fit the HUD's text box).
    pub fn label(self) -> &'static str {
        match self {
            ChannelAction::EnterDungeon => "Entering the dungeon",
            ChannelAction::LeaveEntrance => "Leaving the dungeon",
            ChannelAction::Extract => "Extracting",
            ChannelAction::OpenLoot => "Looting",
            ChannelAction::OpenDoor => "Opening the wall",
        }
    }
}

/// A timed interaction in progress (shared, on the body that channels). Counted down on every
/// machine; only the authoritative machine completes or cancels it (removes it).
#[derive(Component, Debug, Clone, Copy, PartialEq, Serialize, Deserialize)]
pub struct Channel {
    pub action: ChannelAction,
    /// Ticks until it completes (counts down).
    pub ticks_left: u32,
    /// Ticks the whole channel takes (fixed), so the bar's fill is `1 - ticks_left / total_ticks`.
    pub total_ticks: u32,
    /// Where the body's feet were when it started (horizontal), for the movement check.
    pub start_x: f32,
    pub start_z: f32,
}

impl NetState for Channel {
    const ID: &'static str = "gameplay.channel";
}

impl Channel {
    /// A new channel of `total_ticks` (at least 1) started with the feet at `feet`.
    pub fn start(action: ChannelAction, total_ticks: u32, feet: Vec3) -> Self {
        let total_ticks = total_ticks.max(1);
        Self {
            action,
            ticks_left: total_ticks,
            total_ticks,
            start_x: feet.x,
            start_z: feet.z,
        }
    }

    /// How full the bar is, 0 at the start and 1 when it completes. Pure.
    pub fn fraction(&self) -> f32 {
        let done = self.total_ticks.saturating_sub(self.ticks_left);
        (done as f32 / self.total_ticks.max(1) as f32).clamp(0.0, 1.0)
    }

    /// The feet's start place on the ground plane.
    pub fn start_xz(&self) -> Vec2 {
        Vec2::new(self.start_x, self.start_z)
    }
}

/// The last reason a channel ended early (shared, on a body). `serial` grows with each, so the same
/// text twice shows twice; the HUD shows it for a few seconds after it changes.
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct ChannelNotice {
    pub text: String,
    pub serial: u32,
}

impl NetState for ChannelNotice {
    const ID: &'static str = "gameplay.channel_notice";
}

/// Puts `text` into `notice`, with the next serial. Pure.
pub fn next_channel_notice(notice: Option<&ChannelNotice>, text: &str) -> ChannelNotice {
    ChannelNotice {
        text: text.to_string(),
        serial: notice.map_or(0, |notice| notice.serial) + 1,
    }
}

/// Why a channel ended early.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ChannelInterruption {
    /// The feet left the start place by more than the tolerance (or the body was moved).
    Moved,
    /// A hit took hit points from the body (a blocked hit does not).
    Hurt,
    /// The body started an attack or an ability.
    Attacked,
    /// The body died.
    Died,
}

impl ChannelInterruption {
    /// The line the player reads (short: it must fit the HUD's text box).
    pub fn notice(self) -> &'static str {
        match self {
            ChannelInterruption::Moved => "Cancelled: you moved",
            ChannelInterruption::Hurt => "Cancelled: you were hit",
            ChannelInterruption::Attacked => "Cancelled: you attacked",
            ChannelInterruption::Died => "Cancelled",
        }
    }
}

/// Whether a channel that started at `start_xz` is interrupted, and why (the first that applies,
/// in this order: death, a hit, an attack, movement). `tolerance` is the horizontal metres the
/// feet may drift (noise of physics settling). Pure.
pub fn channel_interruption(
    start_xz: Vec2,
    feet: Vec3,
    tolerance: f32,
    alive: bool,
    hurt: bool,
    attacked: bool,
) -> Option<ChannelInterruption> {
    if !alive {
        Some(ChannelInterruption::Died)
    } else if hurt {
        Some(ChannelInterruption::Hurt)
    } else if attacked {
        Some(ChannelInterruption::Attacked)
    } else if start_xz.distance(feet.xz()) > tolerance {
        Some(ChannelInterruption::Moved)
    } else {
        None
    }
}
