//! The first-person camera's numbers.

use bevy::prelude::*;

/// Insert before the plugin to change them.
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct FirstPersonConfig {
    /// How far ahead of the body's middle the eyes are, on the ground, metres (the face's front:
    /// the view must not start inside the head).
    pub forward: f32,
    pub fov_degrees: f32,
}

impl Default for FirstPersonConfig {
    fn default() -> Self {
        Self {
            forward: 0.12,
            fov_degrees: 80.0,
        }
    }
}

impl FirstPersonConfig {
    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        if !(self.forward.is_finite() && self.forward >= 0.0) {
            return Err(format!("forward must be 0 or more, got {}", self.forward));
        }
        if !(1.0..=179.0).contains(&self.fov_degrees) {
            return Err(format!(
                "fov_degrees must be from 1 to 179, got {}",
                self.fov_degrees
            ));
        }
        Ok(())
    }
}
