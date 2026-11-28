//! A swing that hurts what it touches (free aim): the engine's lag-compensated arc cast, then one
//! `HitRequested` per living combatant it touched that the attacker may hurt.

use bevy::prelude::*;
use retreat_engine_api::{ArcCast, cast_arc_at};
use retreat_gameplay_api::{HitKind, HitRequested};

use crate::who::{dead_combatants, may_harm};

/// One swing.
#[derive(Debug, Clone, PartialEq)]
pub struct Swing {
    pub attacker: Entity,
    /// Where the arc starts (the attacker's chest).
    pub origin: Vec3,
    /// The middle of the arc.
    pub forward: Vec3,
    pub arc_degrees: f32,
    pub reach: f32,
    /// Radius of each swept ball.
    pub radius: f32,
    /// Balls across the arc (more for wider arcs).
    pub rays: u32,
    pub damage: u32,
    pub kind: HitKind,
}

/// Casts `swing` as the world was at server tick `view_tick` and writes a hit for each target it
/// touched; returns the targets hit, sorted by name. Call it only where hits are decided.
pub fn swing_hits(world: &mut World, swing: &Swing, view_tick: f64) -> Vec<Entity> {
    let mut exclude = dead_combatants(world);
    exclude.push(swing.attacker);
    let cast = ArcCast {
        origin: swing.origin,
        forward: swing.forward,
        up: Vec3::Y,
        arc_degrees: swing.arc_degrees,
        reach: swing.reach,
        radius: swing.radius,
        rays: swing.rays,
        exclude,
    };
    let mut hit = Vec::new();
    for touched in cast_arc_at(world, &cast, view_tick) {
        if !may_harm(world, Some(swing.attacker), touched.entity) {
            continue;
        }
        world.write_message(HitRequested {
            target: touched.entity,
            attacker: Some(swing.attacker),
            amount: swing.damage,
            kind: swing.kind,
            from: swing.origin,
        });
        hit.push(touched.entity);
    }
    hit
}
