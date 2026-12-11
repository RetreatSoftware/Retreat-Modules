//! First-person camera (2026-12-11, the crawler's view): a `GameCamera` at a player's eyes,
//! looking along the player's `LookAngles`. It only edits a `GameCamera` and marks the followed
//! player with the contract's `SeenFromEyes`; no game state.
//!
//! - `first_person.follow <camera> [player]`: without a player it follows this machine's player,
//!   as soon as there is one. It makes this module the camera's `CameraDriver`, so a camera another
//!   camera module drove is taken over (and `shoulder.follow` takes it back the same way).
//!   `first_person.stop <camera>` leaves the camera where it is.
//! - The eyes are `CharacterSize::eye_height` above the drawn feet (`DrawnPose`, every frame,
//!   `Update`), moved `FirstPersonConfig::forward` ahead of the body's middle on the ground, so the
//!   view starts at the face, not inside the skull. The body's capsule keeps the eyes off walls.
//! - The followed player has `SeenFromEyes` while a camera of this module drives through its
//!   eyes; `character_visuals` then hides its head (and what is worn on it) on this machine only.
//!
//! Numbers: [`FirstPersonConfig`]. Mouse look belongs to the module that turns the player.

mod commands;
mod config;
mod follow;

use bevy::prelude::*;
use retreat_engine_api::{AppCommandExt, DrawnPoseSystems};
use retreat_gameplay_api::add_gameplay_contract;

pub use config::FirstPersonConfig;
pub use follow::{EyeCamera, eye_position};

/// The manifest id, also this module's [`retreat_gameplay_api::CameraDriver`].
pub const MODULE_ID: &str = "first_person_camera";

/// Adds the camera. Insert a [`FirstPersonConfig`] first to change the numbers.
pub struct FirstPersonCameraModulePlugin;

impl Plugin for FirstPersonCameraModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<FirstPersonConfig>();
        if let Err(problem) = app.world().resource::<FirstPersonConfig>().validate() {
            panic!("invalid FirstPersonConfig: {problem}");
        }
        app.register_command(
            "first_person.follow",
            "first_person.follow <camera> [player]",
            commands::follow_command,
        )
        .register_command(
            "first_person.stop",
            "first_person.stop <camera>",
            commands::stop_command,
        )
        .register_command(
            "assert.first_person_eyes",
            "assert.first_person_eyes <camera>",
            commands::assert_eyes_command,
        )
        .add_systems(
            Update,
            (
                follow::track_drawn_poses.before(DrawnPoseSystems),
                follow::place_cameras.after(DrawnPoseSystems),
            ),
        );
    }
}
