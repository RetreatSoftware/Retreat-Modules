//! What characters look like. The numbers and names are data: a game sets them.

use bevy::prelude::*;
use retreat_engine_api::RenderSmoothing;

use crate::layered::LayeredAnimations;
use crate::outfit::ItemLook;

/// One animation clip of the model.
#[derive(Debug, Clone, PartialEq)]
pub struct Clip {
    /// The clip's name in the model file.
    pub name: String,
    /// Playback speed (1 is the file's own).
    pub rate: f32,
    /// For clips of moving: the ground speed (m/s) at which `rate` looks right; the playback then
    /// follows the character's speed. `None` plays at `rate` whatever the speed.
    pub matched_speed: Option<f32>,
}

/// An animated model and which clip shows what.
#[derive(Debug, Clone, PartialEq)]
pub struct CharacterModel {
    /// A glTF path in the app's assets.
    pub path: String,
    /// Uniform scale. The model's origin must be at its feet.
    pub scale: f32,
    /// Turn that points the model's front to -Z, radians.
    pub yaw: f32,
    pub idle: Clip,
    pub walk: Clip,
    pub run: Clip,
    pub air: Clip,
}

/// A skinned character whose clips come from a separate file and play in layers (bone masks):
/// [`LayeredAnimations`] names them. It faces where its player looks (`LookAngles`), so it can
/// walk backwards and sideways.
#[derive(Debug, Clone, PartialEq)]
pub struct LayeredModel {
    /// The skinned body, a glTF path in the app's assets (origin at the feet).
    pub path: String,
    pub scale: f32,
    /// Turn that points the model's front to -Z, radians.
    pub yaw: f32,
    pub animations: LayeredAnimations,
}

/// A game changes this by inserting the resource before adding the plugin. Each player's color is
/// the contract's `PlayerRoster`.
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct CharacterVisualsConfig {
    /// `None` draws the engine's plain shape with its facing.
    pub model: Option<CharacterModel>,
    /// A layered skinned character instead of `model` (set at most one of the two). The dead
    /// play its death clip instead of being hidden.
    pub layered: Option<LayeredModel>,
    /// Replace the model's texture with the player's color instead of tinting it.
    pub flat_colors: bool,
    /// Color each player with its `PlayerRoster` color (on by default). Off keeps the model's own
    /// colors (a human with skin and clothes).
    pub tint_players: bool,
    /// Ground speed below which a character stands (m/s).
    pub idle_below: f32,
    /// Ground speed from which a character runs (m/s).
    pub run_from: f32,
    /// Without the engine's ground readout, a vertical speed above this counts as airborne.
    pub air_vertical_speed: f32,
    /// How characters are drawn between ticks and corrections.
    pub smoothing: RenderSmoothing,
    /// How worn items look on a `layered` model (empty: equipment is not drawn). Each base at most
    /// once.
    pub item_looks: Vec<ItemLook>,
    /// What is not drawn on a player seen from its own eyes (the contract's `SeenFromEyes`, a
    /// first-person camera), on that machine only (empty: nothing is hidden).
    pub eye_view: EyeViewHides,
}

/// The parts of a `layered` model that would cover a first-person view.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct EyeViewHides {
    /// Model nodes (glTF names, `body_head`) not drawn.
    pub parts: Vec<String>,
    /// Socket joints (`socket_head`) whose worn items are not drawn (a helmet).
    pub joints: Vec<String>,
}

impl EyeViewHides {
    pub fn is_empty(&self) -> bool {
        self.parts.is_empty() && self.joints.is_empty()
    }
}

impl Default for CharacterVisualsConfig {
    fn default() -> Self {
        Self {
            model: None,
            layered: None,
            flat_colors: false,
            tint_players: true,
            idle_below: 0.5,
            run_from: 7.5,
            air_vertical_speed: 1.0,
            smoothing: RenderSmoothing::default(),
            item_looks: Vec::new(),
            eye_view: EyeViewHides::default(),
        }
    }
}

impl CharacterVisualsConfig {
    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, value) in [
            ("idle_below", self.idle_below),
            ("run_from", self.run_from),
            ("air_vertical_speed", self.air_vertical_speed),
        ] {
            if !(value.is_finite() && value > 0.0) {
                return Err(format!("{field} must be more than 0, got {value}"));
            }
        }
        if !self.item_looks.is_empty() && self.layered.is_none() {
            return Err("item_looks need a `layered` model to wear them".to_string());
        }
        for (index, look) in self.item_looks.iter().enumerate() {
            if self.item_looks[..index]
                .iter()
                .any(|other| other.base == look.base)
            {
                return Err(format!("item_looks lists base `{}` twice", look.base));
            }
            if look.model.is_empty() {
                return Err(format!("item look `{}` has no model", look.base));
            }
        }
        if !self.eye_view.is_empty() && self.layered.is_none() {
            return Err("eye_view hides parts of a `layered` model: set `layered`".to_string());
        }
        if let Some(layered) = &self.layered {
            if self.model.is_some() {
                return Err("set `model` or `layered`, not both".to_string());
            }
            if !(layered.scale.is_finite() && layered.scale > 0.0 && layered.yaw.is_finite()) {
                return Err("layered scale must be more than 0 and yaw finite".to_string());
            }
            layered.animations.validate()?;
        }
        let Some(model) = &self.model else {
            return Ok(());
        };
        if !(model.scale.is_finite() && model.scale > 0.0 && model.yaw.is_finite()) {
            return Err("model scale must be more than 0 and model yaw finite".to_string());
        }
        for clip in [&model.idle, &model.walk, &model.run, &model.air] {
            if clip
                .matched_speed
                .is_some_and(|speed| speed.is_nan() || speed <= 0.0)
            {
                return Err(format!(
                    "clip `{}`: matched_speed must be more than 0",
                    clip.name
                ));
            }
            if !(clip.rate.is_finite() && clip.rate >= 0.0) {
                return Err(format!("clip `{}`: rate must be 0 or more", clip.name));
            }
        }
        Ok(())
    }
}
