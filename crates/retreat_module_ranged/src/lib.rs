//! Ranged (crawler plan phase 3): bows and staffs, decided with the user (free aim; bows cost
//! stamina, spells with a staff cost mana; the staff's attack is a bolt, a placeholder until the
//! user decides otherwise).
//!
//! One shot:
//! 1. `send_input` (this machine's player): while `ranged_attack` (left mouse) is held with a bow or
//!    a staff in the main hand, the weapon ready and the stamina (bow) or mana (staff) there, it
//!    aims at what the center of the screen shows and issues `ranged.shoot <yaw> <pitch>`.
//! 2. The command checks again, spends the weapon's cost (`WeaponProfile::cost`), starts the
//!    cooldown and makes a contract `Projectile` (source `Ranged`) with the engine's
//!    `spawn_predicted`, so the shooter sees it at once: an arrow ([`RangedConfig::arrow_speed`]) or
//!    a bolt ([`RangedConfig::bolt_speed`]), flying the weapon's reach, damage scaled by the body's
//!    ranged power (bow, agility) or spell power (staff, intelligence).
//! 3. Every machine flies it (the combat kit's `fly_projectiles`): it stops at the first body it
//!    meets; where the game is decided, that hit goes to health (area rules, guards).
//!
//! **Movement** (decided with the user 2026-11-28): a shot started while sprinting cancels the
//! sprint (contract `StopSprint`) and happens; a shot slows the shooter to [`RangedConfig::draw_slow_percent`] of its
//! speed for [`RangedConfig::draw_slow_seconds`] (contract `AttackSlow`).
//!
//! Commands: `ranged.shoot` (from clients), `assert.ranged_shots <entity> <count>`,
//! `assert.projectiles <count>` (this module's in flight). Readout `hud_7_ranged` and a crosshair
//! while a bow or staff is held.

mod commands;
mod looks;

use bevy::prelude::*;
use retreat_combat_kit::fly_projectiles;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, HELD_ONLY, HudAnchor,
    HudKind, HudWidget, InputAction, InputActionSystems, InputKey, NetState, RemovePhysicsBody,
    RetiredEntity, VisualEffects,
};
use retreat_gameplay_api::{
    GameplaySystems, PlayerId, PlayingCharacter, ProjectileSource, add_gameplay_contract,
};
use serde::{Deserialize, Serialize};

pub use looks::{CROSSHAIR_WIDGET, RANGED_WIDGET};

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct RangedConfig {
    /// Metres per second.
    pub arrow_speed: f32,
    pub bolt_speed: f32,
    pub arrow_radius: f32,
    pub bolt_radius: f32,
    /// How long stamina rests after a shot.
    pub stamina_rest_seconds: f32,
    /// Drawing a bow or casting a bolt slows the shooter (contract `AttackSlow`) this long, to this
    /// percent of its speed.
    pub draw_slow_seconds: f32,
    pub draw_slow_percent: u32,
}

impl Default for RangedConfig {
    fn default() -> Self {
        Self {
            arrow_speed: 45.0,
            bolt_speed: 28.0,
            arrow_radius: 0.08,
            bolt_radius: 0.2,
            stamina_rest_seconds: 0.8,
            draw_slow_seconds: 0.5,
            draw_slow_percent: 40,
        }
    }
}

impl RangedConfig {
    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, value) in [
            ("arrow_speed", self.arrow_speed),
            ("bolt_speed", self.bolt_speed),
            ("arrow_radius", self.arrow_radius),
            ("bolt_radius", self.bolt_radius),
        ] {
            if !(value.is_finite() && value > 0.0) {
                return Err(format!("{field} must be more than 0, got {value}"));
            }
        }
        Ok(())
    }
}

/// On every playing character (shared): the shot cooldown and the shots so far.
#[derive(Component, Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct RangedState {
    pub cooldown_ticks: u32,
    pub shots: u32,
}

impl NetState for RangedState {
    const ID: &'static str = "ranged.state";
}

/// Adds ranged weapons. Insert a [`RangedConfig`] first to change the numbers.
pub struct RangedModulePlugin;

impl Plugin for RangedModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<RangedConfig>();
        if let Err(problem) = app.world().resource::<RangedConfig>().validate() {
            panic!("invalid RangedConfig: {problem}");
        }
        app.init_resource::<VisualEffects>()
            .register_net_state::<RangedState>()
            .register_command(
                "ranged.shoot",
                "ranged.shoot <yaw> <pitch>",
                commands::shoot_command,
            )
            .allow_client_command("ranged.shoot")
            .register_command(
                "assert.ranged_shots",
                "assert.ranged_shots <entity> <count>",
                commands::assert_shots_command,
            )
            .register_command(
                "assert.projectiles",
                "assert.projectiles <count>",
                commands::assert_projectiles_command,
            )
            .register_action(InputAction {
                id: "ranged_attack",
                command_line: HELD_ONLY,
                default_keys: &[InputKey::MouseLeft],
            })
            .register_hud_widget(HudWidget {
                id: RANGED_WIDGET,
                anchor: HudAnchor::TopRight,
                kind: HudKind::Text { font_size: 18.0 },
                visible: false,
            })
            .register_hud_widget(HudWidget {
                id: CROSSHAIR_WIDGET,
                anchor: HudAnchor::Center,
                kind: HudKind::Crosshair { size: 18.0 },
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                (
                    commands::send_input
                        .after(InputActionSystems)
                        .before(GameplaySystems::Act),
                    (attach_state, advance_timers, fly)
                        .chain()
                        .in_set(GameplaySystems::Act),
                ),
            )
            .add_systems(Update, (looks::dress_projectiles, looks::show_readout));
    }
}

type NewBodies = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<RangedState>,
    Without<RetiredEntity>,
    Without<RemovePhysicsBody>,
);

fn attach_state(bodies: Query<Entity, NewBodies>, mut commands: Commands) {
    for body in &bodies {
        commands.entity(body).insert(RangedState::default());
    }
}

fn advance_timers(mut bodies: Query<&mut RangedState, Without<RetiredEntity>>) {
    for mut state in &mut bodies {
        if state.cooldown_ticks > 0 {
            state.cooldown_ticks -= 1;
        }
    }
}

fn fly(world: &mut World) {
    fly_projectiles(world, ProjectileSource::Ranged, Color::srgb(1.0, 0.9, 0.5));
}
