//! Melee (crawler plan phase 3): free-aim swings and shield blocks, decided with the user
//! (one-handed melee with a shield that blocks, two-handed melee; hits are what a swing physically
//! touches; attacks cost stamina).
//!
//! One swing:
//! 1. `send_input` (this machine's player): while `melee_attack` (left mouse) is held, the main
//!    hand holds a melee weapon or nothing (bare hands: [`MeleeConfig::fists`]), the weapon is ready,
//!    the guard is down and there is stamina for it, it aims at what the center of the screen shows
//!    and issues `melee.swing <yaw> <pitch> <view_tick>` (sent to the server and predicted). A bow
//!    or staff in the main hand is the `ranged` module's.
//! 2. The command checks again (alive, weapon, ready, guard down), spends the weapon's stamina
//!    (`WeaponProfile::cost`, when the body has `Vitals`), starts the cooldown, counts the swing in
//!    [`MeleeState`] and the contract's `ShownActions` (the animation starts) and keeps it pending
//!    until its **hit time** (the contract's `AttackTiming` share of the weapon's attack time; the
//!    default 0 lands at once). A swinger that dies, raises the guard or takes damage first loses the swing.
//! 3. At the hit time every machine shows a short arc of light from where the swinger stands
//!    along the aim it sent; where the game is decided it casts the arc against everything **as
//!    the attacker saw it** (its view tick moved on by the delay)
//!    (the engine's `cast_arc_at` through the combat kit's `swing_hits`): one-handed
//!    [`MeleeConfig::one_handed_arc_degrees`], two-handed [`MeleeConfig::two_handed_arc_degrees`],
//!    the weapon's reach, damage scaled by the body's melee power (`CharacterStats`). Health judges
//!    the hits (area rules, guards).
//!
//! **Movement** (decided with the user 2026-11-28): a swing started while sprinting cancels the
//! sprint (contract `StopSprint`) and happens; a swing slows the swinger to [`MeleeConfig::swing_slow_percent`] of its
//! speed for [`MeleeConfig::swing_slow_seconds`] (contract `AttackSlow`, applied by movement).
//!
//! **Blocking:** while `melee_block` (right mouse) is held with a shield in the off hand, the body's
//! contract `Guard` is raised (`melee.guard 1`): hits from within [`MeleeConfig::guard_arc_degrees`]
//! in front are blocked for [`MeleeConfig::stamina_per_block`] each; holding the guard drains
//! [`MeleeConfig::guard_stamina_per_second`]; without stamina, the guard drops. No swing while the
//! guard is up.
//!
//! **Sound** (crawler phase 6): [`MeleeConfig::swing_sound`] (default `None`: silent) is heard
//! from the swinger on every machine when its synced swing count rises (`sounds.rs`).
//!
//! Commands: `melee.swing`, `melee.guard <0|1>` (both from clients), `assert.melee_swings <entity>
//! <count>` (started), `assert.melee_landed <entity> <count>` (reached their hit time), `assert.guard <entity> <up|down>`. Readout `hud_6_combat` (the weapon, "Shield up")
//! and a crosshair while a melee weapon (or nothing) is held.

mod commands;
mod input;
mod looks;
mod sounds;
mod state;

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, HELD_ONLY, HudAnchor,
    HudKind, HudWidget, InputAction, InputActionSystems, InputKey, VisualEffects,
};
use retreat_gameplay_api::{
    GameplaySystems, SoundCue, WeaponProfile, WeaponStyle, add_gameplay_contract, validate_cues,
};

pub use looks::{COMBAT_WIDGET, CROSSHAIR_WIDGET};
pub use state::MeleeState;

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct MeleeConfig {
    /// What bare hands do.
    pub fists: WeaponProfile,
    pub one_handed_arc_degrees: f32,
    pub two_handed_arc_degrees: f32,
    /// Radius of the balls a swing sweeps.
    pub swing_radius: f32,
    pub guard_arc_degrees: f32,
    pub stamina_per_block: u32,
    pub guard_stamina_per_second: f32,
    /// How long stamina rests after a swing or while guarding.
    pub stamina_rest_seconds: f32,
    /// A swing slows its swinger (contract `AttackSlow`) this long, to this percent of its speed.
    pub swing_slow_seconds: f32,
    pub swing_slow_percent: u32,
    /// A swing starts, heard from the swinger (`None`: silent).
    pub swing_sound: Option<SoundCue>,
}

impl Default for MeleeConfig {
    fn default() -> Self {
        Self {
            fists: WeaponProfile {
                style: WeaponStyle::OneHanded,
                damage: 4,
                attack_seconds: 0.6,
                reach: 1.3,
                cost: 5,
            },
            one_handed_arc_degrees: 100.0,
            two_handed_arc_degrees: 150.0,
            swing_radius: 0.25,
            guard_arc_degrees: 120.0,
            stamina_per_block: 10,
            guard_stamina_per_second: 6.0,
            stamina_rest_seconds: 0.8,
            swing_slow_seconds: 0.45,
            swing_slow_percent: 50,
            swing_sound: None,
        }
    }
}

impl MeleeConfig {
    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, value) in [
            ("one_handed_arc_degrees", self.one_handed_arc_degrees),
            ("two_handed_arc_degrees", self.two_handed_arc_degrees),
            ("swing_radius", self.swing_radius),
            ("guard_arc_degrees", self.guard_arc_degrees),
            ("guard_stamina_per_second", self.guard_stamina_per_second),
            ("stamina_rest_seconds", self.stamina_rest_seconds),
            ("swing_slow_seconds", self.swing_slow_seconds),
            ("fists.attack_seconds", self.fists.attack_seconds),
            ("fists.reach", self.fists.reach),
        ] {
            if !(value.is_finite() && value >= 0.0) {
                return Err(format!("{field} must be 0 or more, got {value}"));
            }
        }
        if !self.fists.style.is_melee() {
            return Err("fists must be a melee style".to_string());
        }
        validate_cues([&self.swing_sound]).map_err(|problem| format!("swing_sound: {problem}"))
    }

    /// The arc of a swing with `style`.
    pub fn arc_of(&self, style: WeaponStyle) -> f32 {
        if style == WeaponStyle::TwoHanded {
            self.two_handed_arc_degrees
        } else {
            self.one_handed_arc_degrees
        }
    }
}

/// Adds melee. Insert a [`MeleeConfig`] first to change the numbers.
pub struct MeleeModulePlugin;

impl Plugin for MeleeModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<MeleeConfig>();
        if let Err(problem) = app.world().resource::<MeleeConfig>().validate() {
            panic!("invalid MeleeConfig: {problem}");
        }
        app.init_resource::<VisualEffects>()
            .register_net_state::<MeleeState>()
            .register_command(
                "melee.swing",
                "melee.swing <yaw> <pitch> [view_tick]",
                commands::swing_command,
            )
            .register_command("melee.guard", "melee.guard <0|1>", commands::guard_command)
            .allow_client_command("melee.swing")
            .allow_client_command("melee.guard")
            .register_command(
                "assert.melee_swings",
                "assert.melee_swings <entity> <count>",
                commands::assert_swings_command,
            )
            .register_command(
                "assert.melee_landed",
                "assert.melee_landed <entity> <count>",
                commands::assert_landed_command,
            )
            .register_command(
                "assert.guard",
                "assert.guard <entity> <up|down>",
                commands::assert_guard_command,
            )
            .register_action(held("melee_attack", &[InputKey::MouseLeft]))
            .register_action(held("melee_block", &[InputKey::MouseRight]))
            .register_hud_widget(HudWidget {
                id: COMBAT_WIDGET,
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
                commands::cancel_swings_of_the_hurt.in_set(GameplaySystems::Rewards),
            )
            .add_systems(
                FixedUpdate,
                (
                    input::send_input
                        .after(InputActionSystems)
                        .before(GameplaySystems::Act),
                    (
                        state::attach_state,
                        state::advance_timers,
                        state::drain_guards,
                        commands::land_pending_swings,
                    )
                        .chain()
                        .in_set(GameplaySystems::Act),
                    looks::show_other_swings.after(GameplaySystems::Respawned),
                    sounds::play_swing_sounds.after(GameplaySystems::Respawned),
                ),
            )
            .add_systems(Update, looks::show_readout);
    }
}

fn held(id: &'static str, default_keys: &'static [InputKey]) -> InputAction {
    InputAction {
        id,
        command_line: HELD_ONLY,
        default_keys,
    }
}
