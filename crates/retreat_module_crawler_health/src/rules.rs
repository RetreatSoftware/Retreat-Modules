//! Attaching hit points, judging hits and the readout.

use bevy::prelude::*;
use retreat_engine_api::{
    Intangible, NetLocalClient, RemovePhysicsBody, RetiredEntity, UiHud, UiPanels,
};
use retreat_gameplay_api::{
    CharacterStats, CombatFaction, CombatantDied, Guard, Health, HitApplied, HitRequested,
    LookAngles, MILLI, MapAreas, PlayerId, PlayingCharacter, SoloPlayer, Vitals, can_harm,
    guard_blocks, local_player_id, playing_body,
};

use retreat_combat_kit::set_readout;

use crate::{CrawlerHealthConfig, TEST_PANEL};

/// The HUD widget of this machine's health.
pub const HEALTH_WIDGET: &str = "hud_1_health";

type NewPlayers = (
    With<PlayingCharacter>,
    With<PlayerId>,
    Without<Health>,
    Without<RetiredEntity>,
    Without<RemovePhysicsBody>,
);

/// Gives every playing character's body its hit points and side.
pub(crate) fn attach_player_health(
    bodies: Query<(Entity, Option<&CharacterStats>), NewPlayers>,
    config: Res<CrawlerHealthConfig>,
    mut commands: Commands,
) {
    for (body, stats) in &bodies {
        let max = stats.map_or(config.base_max_health, |stats| stats.max_health);
        commands.entity(body).insert((
            Health::full(max),
            CombatFaction::Player,
            crate::HealthRecovery::default(),
        ));
    }
}

/// Keeps players' maximums equal to their stats.
pub(crate) fn follow_max_health(
    mut bodies: Query<(&mut Health, &CharacterStats, &CombatFaction), Without<RetiredEntity>>,
) {
    for (mut health, stats, faction) in &mut bodies {
        if *faction == CombatFaction::Player && health.max() != stats.max_health.max(1) {
            health.set_max(stats.max_health);
        }
    }
}

type Targets<'w, 's> = Query<
    'w,
    's,
    (
        &'static mut Health,
        &'static CombatFaction,
        &'static Transform,
        Option<&'static Guard>,
        Option<&'static LookAngles>,
        Option<&'static mut Vitals>,
        Option<&'static mut crate::HealthRecovery>,
    ),
    Without<RetiredEntity>,
>;

/// What judging hits writes: the messages and the dead players' `Intangible`.
#[derive(bevy::ecs::system::SystemParam)]
pub(crate) struct HitOutputs<'w, 's> {
    applied: MessageWriter<'w, HitApplied>,
    died: MessageWriter<'w, CombatantDied>,
    commands: Commands<'w, 's>,
}

/// Judges every hit of this tick (see the module docs).
pub(crate) fn apply_hits(
    mut requests: MessageReader<HitRequested>,
    mut targets: Targets,
    factions: Query<&CombatFaction, Without<RetiredEntity>>,
    areas: Res<MapAreas>,
    config: Res<CrawlerHealthConfig>,
    mut out: HitOutputs,
) {
    for request in requests.read().copied() {
        let attacker_faction = request
            .attacker
            .and_then(|attacker| factions.get(attacker).ok().copied());
        let Ok((mut health, faction, transform, guard, look, vitals, recovery)) =
            targets.get_mut(request.target)
        else {
            continue;
        };
        if !health.is_alive() || request.attacker == Some(request.target) {
            continue;
        }
        let rules = areas.at(transform.translation).map(|area| area.rules);
        if !can_harm(attacker_faction, *faction, rules.as_ref()) {
            continue;
        }
        let yaw = look.map_or(0.0, |look| look.yaw);
        let mut blocked = false;
        if let Some(guard) = guard
            && guard_blocks(guard, transform.translation, yaw, request.from)
            && let Some(mut vitals) = vitals
        {
            let mut next = *vitals;
            if next.try_spend_stamina(guard.stamina_per_block * MILLI, 0) {
                vitals.set_if_neq(next);
                blocked = true;
            }
        }
        let amount = if blocked { 0 } else { request.amount };
        let mut next = *health;
        let outcome = next.apply_damage(amount);
        health.set_if_neq(next);
        if let Some(mut recovery) = recovery
            && outcome.applied > 0
        {
            let mut pool = *recovery;
            pool.after_damage(outcome.applied, config.recovery_percent);
            recovery.set_if_neq(pool);
        }
        out.applied.write(HitApplied {
            target: request.target,
            attacker: request.attacker,
            amount: outcome.applied,
            kind: request.kind,
            blocked,
            remaining: next.current(),
        });
        if outcome.killed {
            out.died.write(CombatantDied {
                victim: request.target,
                faction: *faction,
                killer: request.attacker,
                position: transform.translation,
            });
            if *faction == CombatFaction::Player {
                out.commands.entity(request.target).insert(Intangible);
            }
        }
    }
}

/// "Health 90 / 100" for this machine's character.
pub(crate) fn show_readout(world: &mut World) {
    let local = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    );
    let health = local
        .and_then(|player| playing_body(world, player))
        .and_then(|(body, _)| world.get::<Health>(body).copied());
    let line = health.map(|health| {
        if health.is_alive() {
            (
                format!("Health {} / {}", health.current(), health.max()),
                Color::srgb(0.95, 0.45, 0.45),
            )
        } else {
            (
                "Dead (the way back to the city comes later)".to_string(),
                Color::srgb(1.0, 0.2, 0.2),
            )
        }
    });
    set_readout(&mut world.resource_mut::<UiHud>(), HEALTH_WIDGET, line);
}

/// The test panel shows while this machine plays, when test commands are on.
pub(crate) fn show_test_panel(world: &mut World) {
    let wanted = world.resource::<CrawlerHealthConfig>().test_commands
        && local_player_id(
            *world.resource::<NetLocalClient>(),
            *world.resource::<SoloPlayer>(),
        )
        .is_some_and(|player| playing_body(world, player).is_some());
    if world.resource::<UiPanels>().is_visible(TEST_PANEL) != wanted {
        world
            .resource_mut::<UiPanels>()
            .set_visible(TEST_PANEL, wanted)
            .expect("registered");
    }
}
