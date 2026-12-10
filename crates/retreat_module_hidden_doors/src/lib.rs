//! Hidden doors (decided 2026-12-10, a generic capability first asked for by Dungeon-Crawler): a
//! fixed wall piece of the map that hides a passage. A character presses the one interaction key
//! (F) next to it, channels, and the wall rolls to one side so the passage is free.
//!
//! - **Doors are game data** ([`HiddenDoorsConfig::doors`], default none): each names a map piece
//!   (`piece`, the name the arena map gives it; its entity is `arena/<piece>`, the rule of
//!   `retreat_module_arena::piece_entity_name`, mirrored by [`piece_entity_name`] because modules
//!   never depend on each other). The piece must be a fixed `PhysicsBody` with a cuboid shape; it
//!   is never moved (fixed bodies never move in the engine).
//! - **Shared state:** one bodyless entity per door, `hidden_door_<piece>` ([`door_entity_name`]),
//!   with [`HiddenDoorState`] (open flag, roll progress in ticks, how often it opened: a few bytes,
//!   sent only while it changes), a `NetPose` at the piece's middle and `NetZoneWide`, so every
//!   client in that piece's area (zone, given by the `areas` module) gets it however far. Spawned
//!   where the game is decided once the piece exists (the map was loaded).
//! - **Reach:** a door can be used while the character's feet are within [`HiddenDoor::reach`]
//!   horizontal metres of the piece's footprint (its box seen from above; 0 when touching it) and
//!   at a height between `reach` below the piece's bottom and its top (pure [`distance_to_piece`]).
//!   The nearest closed door in reach is used (ties by piece name).
//! - **Using one** (`door.use`, action `door_use` on F, a player request routed like `loot.use`):
//!   starts the contract's `Channel` with `ChannelAction::OpenDoor` ("Opening the wall") for
//!   [`HiddenDoor::channel_seconds`] (0: opens at the press). Pressing again cancels. Dying, a hit
//!   that takes points, an attack, moving more than [`HiddenDoorsConfig::cancel_move_metres`]
//!   (`channel_interruption`), leaving reach or the door being opened by someone else cancels it
//!   with a `ChannelNotice` and no effect. Only where the game is decided does it complete or
//!   cancel; every machine counts the bar down. **F is shared** with other modules (portals,
//!   loot): with no closed door of its own in reach, or while the body channels another module's
//!   action, `door.use` does nothing, without an error or a notice.
//! - **Opening** (the completed channel, or `door.open_now`): the door's state turns open and
//!   `opened` rises. On every machine, from that shared state, the piece gets the engine's
//!   `Intangible` (removed again when closed). Why that frees the passage, read from the engine
//!   (Retreat-Engine-3D, 2026-12-10): an intangible body's collider is in its own collision group
//!   that only meets the fixed group (`retreat_engine/src/intangibility.rs`, `groups`), so moving
//!   and character bodies no longer touch it; every cast skips an intangible owner whatever its
//!   kind (`cast_index.rs`, `is_castable`; `physics_queries.rs`), and the character controller's
//!   stepping sweeps are casts (`character_stepping.rs`), so characters walk through and shots fly
//!   through. The piece's `Intangible` is also replicated by the engine by its name (pieces have the
//!   same name on every machine and are never despawned for lacking state, since they have a body).
//! - **The roll** (render only, derived every frame from shared state): [`HiddenDoorState::roll_ticks`]
//!   counts from 0 to [`HiddenDoor::roll_seconds`] in ticks on every machine after opening. The
//!   piece's own drawing is hidden (`HideVisuals`) and a local look entity
//!   `hidden_door_<piece>/look` ([`door_look_name`]) is drawn instead: it moves along
//!   [`HiddenDoor::roll_direction`] by [`HiddenDoor::roll_distance`], eased (smoothstep), while
//!   turning about the horizontal axis perpendicular to the direction by distance / radius (radius:
//!   half the piece's height), a rolling motion (pure [`roll_pose`]). The look is a dirt brown box
//!   the size of the piece, or the game's glTF [`HiddenDoorsConfig::model`] placed at the piece's
//!   middle (unscaled). While closed the look is hidden and the piece draws as the map made it. A
//!   game that draws its own art over the piece hides that art itself while the door is open (read
//!   [`HiddenDoorState`]), and may hide or replace the look (`HideVisuals` on the look entity, or
//!   its own art following the look entity's `Transform`).
//! - **Reset:** the contract's `DungeonReset` for the area holding the piece's middle
//!   (`MapAreas::at`) closes the door again (open off, roll back to 0; the piece is solid again).
//!   A character standing inside it then is pushed out by the physics.
//! - **Sound:** [`HiddenDoorsConfig::open_sound`] (default `None`: silent) is heard at the piece
//!   when `opened` rises (id `hidden_door/<piece>/<opened>`; the first sight of a door is silent).
//!
//! Commands: `door.use`; `door.open_now <door>` and `door.close_now <door>` (`<door>` is the
//! piece name; for scripts and the server, routed to the server; clients may send them only with
//! [`HiddenDoorsConfig::test_commands`]); `assert.door <door> <open|closed>` and
//! `assert.door_rolled <door> <fraction>` (the roll has reached at least that fraction, 0 to 1) on
//! this machine's shared state.

mod channel;
mod commands;
mod door;
mod looks;
mod sounds;

pub use door::{
    HiddenDoorState, RollPose, distance_to_piece, door_entity_name, door_look_name,
    piece_entity_name, roll_pose,
};

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppInputExt, AppNetExt, AppNetStateExt, InputAction, InputKey,
};
use retreat_gameplay_api::{GameplaySystems, SoundCue, add_gameplay_contract, validate_cues};

/// One hidden door (game data).
#[derive(Debug, Clone, PartialEq)]
pub struct HiddenDoor {
    /// The map piece's name (its entity is `arena/<piece>`); also the door's id in commands.
    pub piece: String,
    /// How near the feet must be to the piece's footprint (horizontal metres, more than 0).
    pub reach: f32,
    /// How long opening is channeled (0: at the press).
    pub channel_seconds: f32,
    /// Which way the wall rolls (world, horizontal, unit length).
    pub roll_direction: Vec3,
    /// How far it rolls (metres, 0 or more).
    pub roll_distance: f32,
    /// How long the roll takes (0: at once).
    pub roll_seconds: f32,
}

/// Hidden doors of the game (insert before adding the plugin; the default has no doors).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct HiddenDoorsConfig {
    pub doors: Vec<HiddenDoor>,
    /// How far the feet may drift while channeling before it is cancelled as "moved" (metres).
    pub cancel_move_metres: f32,
    /// A door opening, heard at the piece (`None`: silent).
    pub open_sound: Option<SoundCue>,
    /// A glTF model path in the game's assets drawn for the rolling wall (`None`: a dirt brown box
    /// the size of the piece).
    pub model: Option<String>,
    /// Clients may send `door.open_now` / `door.close_now` (off; a testbed turns it on).
    pub test_commands: bool,
}

impl Default for HiddenDoorsConfig {
    fn default() -> Self {
        Self {
            doors: Vec::new(),
            cancel_move_metres: 0.3,
            open_sound: None,
            model: None,
            test_commands: false,
        }
    }
}

impl HiddenDoorsConfig {
    /// The door of `piece`, if configured.
    pub fn door(&self, piece: &str) -> Option<&HiddenDoor> {
        self.doors.iter().find(|door| door.piece == piece)
    }

    /// Every problem, each naming the field (empty when valid).
    pub fn problems(&self) -> Vec<String> {
        let mut problems = Vec::new();
        if !(self.cancel_move_metres.is_finite() && self.cancel_move_metres >= 0.0) {
            problems.push(format!(
                "cancel_move_metres must be 0 or more, got {}",
                self.cancel_move_metres
            ));
        }
        if let Err(problem) = validate_cues([&self.open_sound]) {
            problems.push(format!("open_sound: {problem}"));
        }
        if self
            .model
            .as_ref()
            .is_some_and(|model| model.trim().is_empty())
        {
            problems.push("model must be a path or None, got an empty text".to_string());
        }
        for (index, door) in self.doors.iter().enumerate() {
            let at = format!("doors[{index}] (`{}`)", door.piece);
            if door.piece.trim().is_empty() {
                problems.push(format!("{at}: piece must name a map piece"));
            }
            if self.doors[..index]
                .iter()
                .any(|earlier| earlier.piece == door.piece)
            {
                problems.push(format!("{at}: piece is listed twice"));
            }
            if !(door.reach.is_finite() && door.reach > 0.0) {
                problems.push(format!(
                    "{at}: reach must be more than 0, got {}",
                    door.reach
                ));
            }
            for (field, value) in [
                ("channel_seconds", door.channel_seconds),
                ("roll_distance", door.roll_distance),
                ("roll_seconds", door.roll_seconds),
            ] {
                if !(value.is_finite() && value >= 0.0) {
                    problems.push(format!("{at}: {field} must be 0 or more, got {value}"));
                }
            }
            let direction = door.roll_direction;
            if !(direction.is_finite()
                && direction.y.abs() < 1e-3
                && (direction.length() - 1.0).abs() < 1e-3)
            {
                problems.push(format!(
                    "{at}: roll_direction must be a horizontal unit vector (y 0, length 1), got {direction}"
                ));
            }
        }
        problems
    }
}

/// Adds hidden doors.
pub struct HiddenDoorsModulePlugin;

impl Plugin for HiddenDoorsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<HiddenDoorsConfig>();
        let config = app.world().resource::<HiddenDoorsConfig>().clone();
        let problems = config.problems();
        if !problems.is_empty() {
            panic!("invalid HiddenDoorsConfig:\n{}", problems.join("\n"));
        }
        app.register_net_state::<HiddenDoorState>()
            .init_resource::<door::DoorPieces>()
            .init_resource::<channel::ChannelEvents>()
            .register_command("door.use", "door.use", channel::use_command)
            .allow_client_command("door.use")
            .register_action(InputAction {
                id: "door_use",
                command_line: "door.use",
                default_keys: &[InputKey::F],
            })
            .register_command(
                "door.open_now",
                "door.open_now <door>",
                commands::open_now_command,
            )
            .register_command(
                "door.close_now",
                "door.close_now <door>",
                commands::close_now_command,
            )
            .register_command(
                "assert.door",
                "assert.door <door> <open|closed>",
                commands::assert_door_command,
            )
            .register_command(
                "assert.door_rolled",
                "assert.door_rolled <door> <fraction>",
                commands::assert_rolled_command,
            )
            .add_systems(
                FixedUpdate,
                (
                    (channel::read_events, channel::run_channels)
                        .chain()
                        .in_set(GameplaySystems::Rewards),
                    (
                        door::note_new_names,
                        door::spawn_doors,
                        door::close_reset_doors,
                        door::advance_rolls,
                        door::sync_piece_tangibility,
                    )
                        .chain()
                        .in_set(GameplaySystems::Drops),
                    sounds::play_open_sounds.after(GameplaySystems::Drops),
                ),
            )
            .add_systems(Update, looks::dress_doors);
        if config.test_commands {
            app.allow_client_command("door.open_now")
                .allow_client_command("door.close_now");
        }
    }
}
