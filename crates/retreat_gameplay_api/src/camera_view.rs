//! Which camera module drives a camera, and whose eyes it looks through (2026-12-11, the
//! crawler's first-person view). Render only: never replicated, set on each machine.

use bevy::prelude::*;

/// The module (its manifest id) that places this `GameCamera` after a follow command. Every camera
/// module's follow command sets it, and each module places only the cameras whose driver is its
/// own id, so following with another module takes the camera over without a stop command.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct CameraDriver(pub &'static str);

/// On a player a camera of this machine looks through the eyes of (set and removed every frame
/// by the camera module). Visual modules hide what would cover that view (the head, a helmet).
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct SeenFromEyes;
