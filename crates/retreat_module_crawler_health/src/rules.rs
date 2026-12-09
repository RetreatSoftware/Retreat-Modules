//! Attaching hit points, judging hits and the readout.

use bevy::prelude::*;
use retreat_engine_api::{
    Intangible, NetLocalClient, RemovePhysicsBody, RetiredEntity, UiHud, UiPanels,
};
use retreat_gameplay_api::{
    CharacterStats, CombatFaction, CombatantDied, Guard, Health, HitApplied, HitRequested, HitStun,
    LookAngles, MILLI, MapAreas, PartyMember, PlayerId, PlayingCharacter, Protection,
    ReviveRequested, SoloPlayer, Vitals, can_harm, guard_blocks, local_player_id, playing_body,
    same_party, ticks_from_seconds,
};
use retreat_gameplay_api::{ReadoutFact, readout_covered};

use retreat_combat_kit::set_readout;

use crate::sounds::CombatSoundCounts;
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
        Has<Protection>,
    ),
    Without<RetiredEntity>,
>;

/// What judging hits writes: the messages, the dead players' `Intangible` and the sound counts.
#[derive(bevy::ecs::system::SystemParam)]
pub(crate) struct HitOutputs<'w, 's> {
    applied: MessageWriter<'w, HitApplied>,
    died: MessageWriter<'w, CombatantDied>,
    commands: Commands<'w, 's>,
    counts: Query<'w, 's, &'static mut CombatSoundCounts, Without<RetiredEntity>>,
    /// Which judged entities are players (a player victim also counts its own death).
    victims: Query<'w, 's, &'static PlayerId, Without<RetiredEntity>>,
}

impl HitOutputs<'_, '_> {
    /// Changes the sound counts of `entity` (if it has them).
    fn count(&mut self, entity: Entity, change: impl FnOnce(&mut CombatSoundCounts)) {
        if let Ok(mut counts) = self.counts.get_mut(entity) {
            let mut next = *counts;
            change(&mut next);
            counts.set_if_neq(next);
        }
    }
}

/// One tick off every hit stun (on every machine, so the stun ends in the same tick everywhere).
pub(crate) fn count_down_hit_stun(mut stuns: Query<&mut HitStun, Without<RetiredEntity>>) {
    for mut stun in &mut stuns {
        if stun.active() {
            stun.ticks_left -= 1;
        }
    }
}

/// Judges every hit of this tick (see the module docs).
#[allow(clippy::too_many_arguments)]
pub(crate) fn apply_hits(
    mut requests: MessageReader<HitRequested>,
    mut targets: Targets,
    factions: Query<&CombatFaction, Without<RetiredEntity>>,
    parties: Query<&PartyMember, Without<RetiredEntity>>,
    areas: Res<MapAreas>,
    config: Res<CrawlerHealthConfig>,
    time: Res<Time<Fixed>>,
    mut out: HitOutputs,
) {
    let stun_ticks = ticks_from_seconds(config.hit_stun_seconds, time.timestep());
    for request in requests.read().copied() {
        let attacker_faction = request
            .attacker
            .and_then(|attacker| factions.get(attacker).ok().copied());
        let Ok((mut health, faction, transform, guard, look, vitals, recovery, protected)) =
            targets.get_mut(request.target)
        else {
            continue;
        };
        // Arrival protection (crawler phase 4): nothing lands on a protected character.
        if !health.is_alive() || request.attacker == Some(request.target) || protected {
            continue;
        }
        let rules = areas.at(transform.translation).map(|area| area.rules);
        // Party members never hurt each other (crawler phase 5).
        let party = |entity: Entity| parties.get(entity).ok().copied();
        let together = same_party(request.attacker.and_then(party), party(request.target));
        if !can_harm(attacker_faction, *faction, rules.as_ref(), together) {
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
        let at = transform.translation;
        if blocked {
            out.count(request.target, |counts| counts.blocks += 1);
        } else if outcome.killed {
            // The dead leave the place this tick, so a death is heard from its killer; a player
            // also counts its own (see `sounds.rs`).
            let killer = request
                .attacker
                .filter(|attacker| out.counts.contains(*attacker));
            let victim_player = out.victims.get(request.target).ok().map(|player| player.0);
            if let Some(killer) = killer {
                out.count(killer, |counts| {
                    counts.kills += 1;
                    counts.last_kill_at = at;
                    counts.last_kill_victim = victim_player;
                });
            }
            if killer.is_none() || victim_player.is_some() {
                out.count(request.target, |counts| {
                    counts.deaths += 1;
                    counts.last_death_at = at;
                    counts.last_death_heard_by_all = killer.is_none();
                });
            }
        } else if outcome.applied > 0 {
            out.count(request.target, |counts| counts.hits += 1);
            if *faction == CombatFaction::Player && stun_ticks > 0 {
                // The hit reaction: nothing else for the player until it ends (contract `HitStun`).
                out.commands.entity(request.target).insert(HitStun {
                    ticks_left: stun_ticks,
                });
            }
        }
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

/// Brings back to life with full health every body death return asked for (crawler phase 4).
pub(crate) fn revive_requested(
    mut requests: MessageReader<ReviveRequested>,
    mut bodies: Query<(&mut Health, Option<&mut crate::HealthRecovery>), Without<RetiredEntity>>,
    mut commands: Commands,
) {
    for request in requests.read() {
        let Ok((mut health, recovery)) = bodies.get_mut(request.target) else {
            continue;
        };
        health.set_if_neq(Health::full(health.max()));
        if let Some(mut recovery) = recovery {
            recovery.set_if_neq(crate::HealthRecovery::default());
        }
        commands.entity(request.target).remove::<Intangible>();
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
            ("Dead".to_string(), Color::srgb(1.0, 0.2, 0.2))
        }
    });
    // A HUD module that draws hit points itself covers this line (contract `ReadoutsCovered`).
    let line = line.filter(|_| !readout_covered(world, ReadoutFact::Health));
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
