//! Abilities (crawler plan phase 3): data-defined abilities built from the contract's generic
//! effects (`AbilityEffect`), decided with the user (mana for spells, plus cooldowns; a class
//! brings abilities at 10, 15, 20 and 25). Which abilities a character has is the contract's
//! `KnownAbilities` (written by progression); what they do is the game's `AbilityCatalog`.
//!
//! **Casting:** the keys 1 to 4 (actions `ability_1`..`ability_4`, command `abilities.slot <n>`)
//! pick the n-th known ability of this machine's character, aim where the screen's center shows and
//! issue `abilities.cast <ability> <yaw> <pitch> <view_tick>` (sent and predicted). The command
//! checks the caster is alive, knows the ability, its cooldown is over and it can pay the ability's
//! mana and stamina; then it pays, starts the cooldown (in [`AbilityState`]) and does the effect:
//! - `Strike`: a swing in front (the combat kit's lag-compensated arc), damage by melee power;
//! - `Burst`: everything the caster may hurt within the radius, damage by spell power;
//! - `Bolt`: a flying contract `Projectile` (source `Ability`), damage by spell power;
//! - `Heal`: the caster's hit points, scaled by spell power (also predicted);
//! - `Buff`: a contract `Buff` on the caster's `ActiveBuffs` (renewed by casting again; counted
//!   down every tick, removed at 0), which progression adds to the stats;
//! - `Dash`: a contract `ForcedMotion` forward, which character movement follows.
//!
//! A cast cancels the caster's sprint (contract `StopSprint`; decided with the user 2026-11-28).
//! Hits are judged only where the game is decided; health applies them.
//! Commands: `abilities.cast` (from clients), `abilities.slot <1-4>` (this machine), assertions
//! `assert.ability_casts <entity> <count>`, `assert.buff <entity> <stat> <amount>`. Readout
//! `hud_5_abilities`: each known ability with its key and cooldown.

mod cast;
mod looks;

use bevy::prelude::*;
use retreat_combat_kit::fly_projectiles;
use retreat_engine_api::{
    AppCommandExt, AppHudExt, AppInputExt, AppNetExt, AppNetStateExt, HudAnchor, HudKind,
    HudWidget, InputAction, InputKey, NetState, RemovePhysicsBody, RetiredEntity, VisualEffects,
};
use retreat_gameplay_api::{
    ActiveBuffs, GameplaySystems, PlayerId, PlayingCharacter, ProjectileSource,
    add_gameplay_contract,
};
use serde::{Deserialize, Serialize};

pub use looks::ABILITIES_WIDGET;

/// How many ability keys there are (`ability_1`..).
pub const ABILITY_SLOTS: usize = 4;

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct AbilitiesConfig {
    /// Radius of a strike's swept balls.
    pub strike_radius: f32,
    /// How long stamina rests after an ability that costs stamina.
    pub stamina_rest_seconds: f32,
}

impl Default for AbilitiesConfig {
    fn default() -> Self {
        Self {
            strike_radius: 0.3,
            stamina_rest_seconds: 0.8,
        }
    }
}

/// On every playing character (shared): the cooldowns running (ability id, ticks left; sorted by
/// id) and the casts so far.
#[derive(Component, Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
pub struct AbilityState {
    pub cooldowns: Vec<(String, u32)>,
    pub casts: u32,
}

impl NetState for AbilityState {
    const ID: &'static str = "abilities.state";
}

impl AbilityState {
    /// Ticks until `ability` may be cast again (0: ready).
    pub fn cooldown(&self, ability: &str) -> u32 {
        self.cooldowns
            .iter()
            .find(|(id, _)| id == ability)
            .map_or(0, |(_, ticks)| *ticks)
    }

    /// Starts `ability`'s cooldown.
    pub fn start(&mut self, ability: &str, ticks: u32) {
        self.cooldowns.retain(|(id, _)| id != ability);
        if ticks > 0 {
            self.cooldowns.push((ability.to_string(), ticks));
            self.cooldowns.sort();
        }
    }

    /// One tick of every cooldown; finished ones leave the list.
    pub fn advance(&mut self) {
        for (_, ticks) in &mut self.cooldowns {
            *ticks = ticks.saturating_sub(1);
        }
        self.cooldowns.retain(|(_, ticks)| *ticks > 0);
    }
}

/// Adds abilities. Insert an [`AbilitiesConfig`] and the game's `AbilityCatalog` first.
pub struct AbilitiesModulePlugin;

impl Plugin for AbilitiesModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<AbilitiesConfig>()
            .init_resource::<VisualEffects>()
            .register_net_state::<AbilityState>()
            .register_command(
                "abilities.cast",
                "abilities.cast <ability> <yaw> <pitch> [view_tick]",
                cast::cast_command,
            )
            .allow_client_command("abilities.cast")
            .register_command("abilities.slot", "abilities.slot <1-4>", cast::slot_command)
            .register_command(
                "assert.ability_casts",
                "assert.ability_casts <entity> <count>",
                cast::assert_casts_command,
            )
            .register_command(
                "assert.buff",
                "assert.buff <entity> <stat> <amount>",
                cast::assert_buff_command,
            )
            .register_hud_widget(HudWidget {
                id: ABILITIES_WIDGET,
                anchor: HudAnchor::TopRight,
                kind: HudKind::Text { font_size: 18.0 },
                visible: false,
            })
            .add_systems(
                FixedUpdate,
                (attach_state, advance_timers, fly)
                    .chain()
                    .in_set(GameplaySystems::Act),
            )
            .add_systems(Update, (looks::dress_bolts, looks::show_readout));
        app.register_action(InputAction {
            id: "ability_1",
            command_line: "abilities.slot 1",
            default_keys: &[InputKey::Digit1],
        })
        .register_action(InputAction {
            id: "ability_2",
            command_line: "abilities.slot 2",
            default_keys: &[InputKey::Digit2],
        })
        .register_action(InputAction {
            id: "ability_3",
            command_line: "abilities.slot 3",
            default_keys: &[InputKey::Digit3],
        })
        .register_action(InputAction {
            id: "ability_4",
            command_line: "abilities.slot 4",
            default_keys: &[InputKey::Digit4],
        });
    }
}

type NewBodies = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<AbilityState>,
    Without<RetiredEntity>,
    Without<RemovePhysicsBody>,
);

fn attach_state(bodies: Query<Entity, NewBodies>, mut commands: Commands) {
    for body in &bodies {
        commands.entity(body).insert(AbilityState::default());
    }
}

/// Cooldowns and buffs count down every tick.
fn advance_timers(
    mut bodies: Query<(&mut AbilityState, Option<&mut ActiveBuffs>), Without<RetiredEntity>>,
) {
    for (mut state, buffs) in &mut bodies {
        if !state.cooldowns.is_empty() {
            state.advance();
        }
        if let Some(mut buffs) = buffs
            && !buffs.0.is_empty()
        {
            for buff in &mut buffs.0 {
                buff.ticks_left = buff.ticks_left.saturating_sub(1);
            }
            buffs.0.retain(|buff| buff.ticks_left > 0);
        }
    }
}

fn fly(world: &mut World) {
    fly_projectiles(world, ProjectileSource::Ability, Color::srgb(0.6, 0.7, 1.0));
}
