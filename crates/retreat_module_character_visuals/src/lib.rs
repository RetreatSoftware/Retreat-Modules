//! How player characters look. Render only: it derives everything from shared state on each machine
//! and changes nothing in the simulation, so it works with any module that creates `PlayerId`
//! entities and with no movement module at all.
//!
//! For every player, each frame:
//! - [`CharacterVisual`]: the configured model (or the engine's plain shape), turned to where the
//!   character moves (it keeps that facing when it stops; before it ever moved, where it looks;
//!   another player's facing follows its drawn movement, [`facing_of_drawn_movement`]),
//!   playing the clip for what it does ([`locomotion_of`]: idle, walk, run, air);
//! - [`EntityColor`]: the player's color in the contract's `PlayerRoster` (replacing the texture
//!   with `flat_colors`);
//! - `HideVisuals` while its `Health` is 0;
//! - on a machine with a player, [`RenderSmoothing`], and `RemoteInterpolation` on every other
//!   player (drawn from the server's past states, which lag compensation judges shots against).
//!
//! The model, its clips and the thresholds are [`CharacterVisualsConfig`]; a game sets
//! them. The default is the plain shape.
//!
//! **Layered characters** (`CharacterVisualsConfig::layered`, the crawler's human, 2026-12-01): a
//! skinned body playing clips from a separate file in three layers (base, arms, upper), chosen
//! each frame by the pure [`Animator`] from shared state only: velocity and ground, `LookAngles`
//! (the character faces where its player looks, so it walks backwards and sideways), `Health`
//! (a drop flinches, 0 plays the death and holds it; the dead are not hidden), `Guard` (block
//! raise and hold) and the contract's `ShownActions` (weapon stance from the main hand; a rise of
//! attacks, abilities or dodges starts that clip). Every other player is animated the same way on
//! every machine. Commands `visuals.freeze`, `visuals.pose`, `assert.visuals_clip`.
//!
//! **Worn items** (`CharacterVisualsConfig::item_looks`, 2026-12-08): every player's contract
//! `ShownEquipment` (the base per slot) becomes the engine's `CharacterOutfit` through the game's
//! [`ItemLook`]s: weapons and helmets on socket joints, armor skinned to the same skeleton,
//! hiding the body parts it replaces (the pure [`outfit_for`]).
//!
//! **Seen from the eyes** (`CharacterVisualsConfig::eye_view`, 2026-12-11): a player with the
//! contract's `SeenFromEyes` (a first-person camera on this machine looks through its eyes) is
//! drawn without the eye view's parts (the head) and without what is worn on its joints (a
//! helmet), so they never cover the view ([`eye_view_outfit`]). Other machines draw it whole.

mod animate;
mod commands;
mod config;
mod dress;
mod layered;
mod locomotion;
mod outfit;
mod remote_facing;

use bevy::prelude::*;
use retreat_engine_api::{AppCommandExt, DrawnPoseSystems};
use retreat_gameplay_api::add_gameplay_contract;

pub use config::{CharacterModel, CharacterVisualsConfig, Clip, EyeViewHides, LayeredModel};
pub use dress::VisualMotion;
pub use layered::{
    Action, ActionSplit, AnimationLayer, Animator, AnimatorInput, ClipInfo, DirectionalGait,
    FourWays, GaitChoice, LayerClip, LayeredAnimations, Seen, WeaponClips, combo_attack_action,
    direction_weights, dodge_clip, gait_for, relative_ground_velocity,
};
pub use locomotion::{Locomotion, clips_for, facing_of, locomotion_of};
pub use outfit::{ItemLook, eye_view_outfit, outfit_for};
pub use remote_facing::facing_of_drawn_movement;

/// Adds the looks. Insert a [`CharacterVisualsConfig`] first to choose a model.
pub struct CharacterVisualsModulePlugin;

impl Plugin for CharacterVisualsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<CharacterVisualsConfig>();
        if let Err(problem) = app.world().resource::<CharacterVisualsConfig>().validate() {
            panic!("invalid CharacterVisualsConfig: {problem}");
        }
        app.register_command(
            "assert.visuals_state",
            "assert.visuals_state <player> <idle|walk|run|air>",
            commands::assert_state_command,
        )
        .register_command(
            "assert.visuals_facing",
            "assert.visuals_facing <player> <yaw> <tolerance>",
            commands::assert_facing_command,
        )
        .register_command(
            "assert.visuals_color",
            "assert.visuals_color <player> <color number>",
            commands::assert_color_command,
        )
        .register_command(
            "assert.visuals_hidden",
            "assert.visuals_hidden <player> <true|false>",
            commands::assert_hidden_command,
        )
        .register_command(
            "visuals.freeze",
            "visuals.freeze <player|me> <on|off>",
            commands::freeze_command,
        )
        .register_command(
            "visuals.pose",
            "visuals.pose <player|me> <clip|off> [seconds]",
            commands::pose_command,
        )
        .register_command(
            "assert.visuals_clip",
            "assert.visuals_clip <player|me> <base|arms|upper> <clip|nothing>",
            commands::assert_clip_command,
        )
        // After the fixed ticks of the frame and before the engine draws (`Update`).
        .add_systems(
            PreUpdate,
            (
                animate::animate_layered_characters,
                dress::dress_players,
                outfit::dress_outfits,
            )
                .chain(),
        )
        .add_systems(
            Update,
            remote_facing::face_remote_players.after(DrawnPoseSystems),
        );
    }
}
