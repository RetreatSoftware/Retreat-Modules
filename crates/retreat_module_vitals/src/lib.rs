//! Vitals (crawler plan phase 3): stamina (attacks, sprint, dodge) and mana (spells), decided with
//! the user. The pools are the contract's `Vitals` on every playing character's body (shared, so a
//! client predicts its own spending); this module gives them, keeps their maximums equal to the
//! body's `CharacterStats` (else [`VitalsConfig`]'s bases) and regenerates them every tick:
//! stamina only after its rest (spenders set the pause through `Vitals::try_spend_stamina`, with
//! [`VitalsConfig::stamina_rest_seconds`] as the usual value), mana always. The dead do not
//! regenerate.
//!
//! Spending belongs to the modules that act (movement, melee, ranged, abilities), through the
//! contract's `Vitals` methods, so this module is optional: without it nobody has pools and
//! spenders do not check them.
//!
//! Commands: `vitals.set <entity> <stamina> <mana>` (scripts), `assert.vitals <entity> <stamina>
//! <mana>` (whole points). Readout: "Stamina 80 / 100   Mana 40 / 50" (HUD widget `hud_2_vitals`).

use bevy::prelude::*;
use retreat_combat_kit::{named, set_readout};
use retreat_engine_api::{
    AppCommandExt, AppHudExt, CommandArgs, CommandOutcome, CommandResult, HudAnchor, HudKind,
    HudWidget, NetLocalClient, RemovePhysicsBody, RetiredEntity, UiHud,
};
use retreat_gameplay_api::{
    CharacterStats, GameplaySystems, Health, MILLI, PlayerId, PlayingCharacter, SoloPlayer, Vitals,
    add_gameplay_contract, local_player_id, playing_body,
};
use retreat_gameplay_api::{ReadoutFact, readout_covered};

/// The HUD widget of this machine's pools.
pub const VITALS_WIDGET: &str = "hud_2_vitals";

/// Placeholder numbers (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct VitalsConfig {
    /// Pools of a character without `CharacterStats`.
    pub base_stamina: u32,
    pub base_mana: u32,
    pub stamina_per_second: f32,
    pub mana_per_second: f32,
}

impl Default for VitalsConfig {
    fn default() -> Self {
        Self {
            base_stamina: 100,
            base_mana: 50,
            stamina_per_second: 25.0,
            mana_per_second: 2.0,
        }
    }
}

impl VitalsConfig {
    /// What is wrong, naming the field.
    pub fn validate(&self) -> Result<(), String> {
        for (field, value) in [
            ("stamina_per_second", self.stamina_per_second),
            ("mana_per_second", self.mana_per_second),
        ] {
            if !(value.is_finite() && value >= 0.0) {
                return Err(format!("{field} must be 0 or more, got {value}"));
            }
        }
        Ok(())
    }
}

/// Thousandths of a point regenerated per tick for `per_second` (rounded, the same everywhere).
pub fn milli_per_tick(per_second: f32, tick: std::time::Duration) -> u32 {
    (per_second * MILLI as f32 * tick.as_secs_f32()).round() as u32
}

/// One tick of regeneration (pure): stamina after its rest, mana always, never above the top.
pub fn regenerate(vitals: &mut Vitals, stamina_milli: u32, mana_milli: u32) {
    if vitals.stamina_rest_ticks > 0 {
        vitals.stamina_rest_ticks -= 1;
    } else {
        vitals.stamina_milli =
            (vitals.stamina_milli + stamina_milli).min(vitals.stamina_max * MILLI);
    }
    vitals.mana_milli = (vitals.mana_milli + mana_milli).min(vitals.mana_max * MILLI);
}

/// Adds vitals. Insert a [`VitalsConfig`] first to change the numbers.
pub struct VitalsModulePlugin;

impl Plugin for VitalsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<VitalsConfig>();
        if let Err(problem) = app.world().resource::<VitalsConfig>().validate() {
            panic!("invalid VitalsConfig: {problem}");
        }
        app.register_command(
            "vitals.set",
            "vitals.set <entity> <stamina> <mana>",
            set_command,
        )
        .register_command(
            "assert.vitals",
            "assert.vitals <entity> <stamina> <mana>",
            assert_command,
        )
        .register_hud_widget(HudWidget {
            id: VITALS_WIDGET,
            anchor: HudAnchor::TopRight,
            kind: HudKind::Text { font_size: 20.0 },
            visible: false,
        })
        .add_systems(
            FixedUpdate,
            (attach_vitals, follow_maximums, regenerate_all)
                .chain()
                .in_set(GameplaySystems::Progress),
        )
        .add_systems(Update, show_readout);
    }
}

type NewPlayers = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<Vitals>,
    Without<RetiredEntity>,
    Without<RemovePhysicsBody>,
);

fn maximums(stats: Option<&CharacterStats>, config: &VitalsConfig) -> (u32, u32) {
    stats.map_or((config.base_stamina, config.base_mana), |stats| {
        (stats.max_stamina, stats.max_mana)
    })
}

fn attach_vitals(
    bodies: Query<(Entity, Option<&CharacterStats>), NewPlayers>,
    config: Res<VitalsConfig>,
    mut commands: Commands,
) {
    for (body, stats) in &bodies {
        let (stamina, mana) = maximums(stats, &config);
        commands.entity(body).insert(Vitals::full(stamina, mana));
    }
}

fn follow_maximums(
    mut bodies: Query<(&mut Vitals, Option<&CharacterStats>), Without<RetiredEntity>>,
    config: Res<VitalsConfig>,
) {
    for (mut vitals, stats) in &mut bodies {
        let (stamina, mana) = maximums(stats, &config);
        if (vitals.stamina_max, vitals.mana_max) != (stamina, mana) {
            vitals.set_maximums(stamina, mana);
        }
    }
}

fn regenerate_all(
    mut bodies: Query<(&mut Vitals, Option<&Health>), Without<RetiredEntity>>,
    config: Res<VitalsConfig>,
    time: Res<Time<Fixed>>,
) {
    let stamina = milli_per_tick(config.stamina_per_second, time.timestep());
    let mana = milli_per_tick(config.mana_per_second, time.timestep());
    for (mut vitals, health) in &mut bodies {
        if health.is_some_and(|health| !health.is_alive()) {
            continue;
        }
        let mut next = *vitals;
        regenerate(&mut next, stamina, mana);
        vitals.set_if_neq(next);
    }
}

fn show_readout(world: &mut World) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let vitals = local
        .and_then(|player| playing_body(world, player))
        .and_then(|(body, _)| world.get::<Vitals>(body).copied());
    let line = vitals.map(|vitals| {
        (
            format!(
                "Stamina {} / {}   Mana {} / {}",
                vitals.stamina(),
                vitals.stamina_max,
                vitals.mana(),
                vitals.mana_max
            ),
            Color::srgb(0.6, 0.85, 1.0),
        )
    });
    // A HUD module that draws the pools itself covers this line (contract `ReadoutsCovered`).
    let line = line.filter(|_| !readout_covered(world, ReadoutFact::Vitals));
    set_readout(&mut world.resource_mut::<UiHud>(), VITALS_WIDGET, line);
}

fn vitals_of(
    world: &mut World,
    args: &CommandArgs,
) -> Result<Entity, retreat_engine_api::CommandError> {
    let name: String = args.parse(0, "entity")?;
    let entity =
        named(world, &name).ok_or_else(|| args.failure(format!("there is no entity `{name}`")))?;
    if world.get::<Vitals>(entity).is_none() {
        return Err(args.failure(format!("`{name}` has no stamina or mana")));
    }
    Ok(entity)
}

/// `vitals.set <entity> <stamina> <mana>`: whole points, kept within the maximums.
fn set_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let stamina: u32 = args.parse(1, "stamina")?;
    let mana: u32 = args.parse(2, "mana")?;
    let entity = vitals_of(world, args)?;
    let mut vitals = *world.get::<Vitals>(entity).expect("checked");
    vitals.stamina_milli = stamina.min(vitals.stamina_max) * MILLI;
    vitals.mana_milli = mana.min(vitals.mana_max) * MILLI;
    world.entity_mut(entity).insert(vitals);
    Ok(CommandOutcome::Continue)
}

/// `assert.vitals <entity> <stamina> <mana>`.
fn assert_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(3)?;
    let stamina: u32 = args.parse(1, "stamina")?;
    let mana: u32 = args.parse(2, "mana")?;
    let entity = vitals_of(world, args)?;
    let vitals = *world.get::<Vitals>(entity).expect("checked");
    if (vitals.stamina(), vitals.mana()) != (stamina, mana) {
        return Err(args.failure(format!(
            "it has {} stamina and {} mana, expected {stamina} and {mana}",
            vitals.stamina(),
            vitals.mana()
        )));
    }
    Ok(CommandOutcome::Continue)
}
