//! PvP rules (crawler plan phase 4).
//!
//! **Who may hurt whom** is one rule for every module, so it lives in the contract and is applied
//! by the module that judges hits (`crawler_health`): nobody is hurt in a safe area (the city),
//! players hurt players only where the area allows PvP (the dungeons: the bible's unrestricted
//! dungeon PvP), monsters never hurt monsters (`can_harm`), and no hit lands on a character with
//! the contract's `Protection` (an arrival). Parties come with the party module (phase 5). No other
//! penalty exists for killing a player.
//!
//! **Kill reveal** (this module; the bible: a player kill briefly and subtly reveals the killer on
//! the minimap): on the contract's `CombatantDied` of a player whose killer is another player
//! (`CombatFaction::Player`), where the game is decided, a mark `reveal_<n>` with the contract's
//! `MapMarker` (kill reveal) appears at the killer and, with
//! [`PvpRulesConfig::follow_killer`], follows it for [`PvpRulesConfig::reveal_seconds`]; it is
//! sent to everyone in the killer's area however far (`NetZoneWide`). Kills by monsters or the
//! world reveal nothing. How faint it looks is up to the minimap.
//!
//! Assertions: `assert.kill_reveals <count>` (reveals this machine sees now) and
//! `assert.kill_reveals_seen <count>` (different reveals this machine has seen since it started:
//! a network script cannot time a 5 s mark on a loaded machine; crawler phase 6).

use bevy::ecs::message::MessageCursor;
use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, CommandArgs, CommandOutcome, CommandResult, NetPose, NetZoneWide,
    RemoveNetEntity, RetiredEntity,
};
use retreat_gameplay_api::{
    CharacterSize, CombatFaction, CombatantDied, GameplaySystems, MapMarker, MarkerKind,
    add_gameplay_contract, is_authority, ticks_from_seconds,
};

/// Placeholder numbers and switches (insert before adding the plugin to change).
#[derive(Resource, Debug, Clone, PartialEq)]
pub struct PvpRulesConfig {
    /// How long the killer is revealed.
    pub reveal_seconds: f32,
    /// The mark follows the killer (on) or stays where the killer stood at the kill (off).
    pub follow_killer: bool,
}

impl Default for PvpRulesConfig {
    fn default() -> Self {
        Self {
            reveal_seconds: 5.0,
            follow_killer: true,
        }
    }
}

/// On a reveal mark, where the game is decided: whom it follows and the ticks it has left.
#[derive(Component, Debug, Clone, Copy, PartialEq, Eq)]
pub struct KillReveal {
    pub killer: Entity,
    pub ticks_left: u32,
}

/// Numbers the reveal marks of this machine.
#[derive(Resource, Debug, Default)]
struct RevealCount(u64);

/// Adds the PvP rules.
pub struct PvpRulesModulePlugin;

impl Plugin for PvpRulesModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        app.init_resource::<PvpRulesConfig>();
        let config = app.world().resource::<PvpRulesConfig>().clone();
        if !(config.reveal_seconds.is_finite() && config.reveal_seconds > 0.0) {
            panic!("invalid PvpRulesConfig: reveal_seconds must be more than 0");
        }
        app.init_resource::<RevealCount>()
            .init_resource::<SeenKillReveals>()
            .register_command(
                "assert.kill_reveals",
                "assert.kill_reveals <count>",
                assert_reveals_command,
            )
            .register_command(
                "assert.kill_reveals_seen",
                "assert.kill_reveals_seen <count>",
                assert_seen_command,
            )
            // In the tick too (fixed 2026-12-10, Dungeon-Crawler's browser full loop in the check
            // queue): a loaded real-time server runs several ticks in one frame, so a script line
            // in the tick after the kill ran before `Last` had noted the reveal. `Last` stays for
            // reveals that reach a client between ticks.
            .add_systems(Last, remember_seen_reveals)
            .add_systems(
                FixedUpdate,
                (
                    reveal_killers,
                    follow_and_age_reveals,
                    remember_seen_reveals,
                )
                    .chain()
                    .in_set(GameplaySystems::Rewards),
            );
    }
}

/// Whether a death reveals its killer: a player killed by another player (pure).
pub fn reveals_killer(victim: CombatFaction, killer: Option<CombatFaction>) -> bool {
    victim == CombatFaction::Player && killer == Some(CombatFaction::Player)
}

fn reveal_killers(world: &mut World, mut cursor: Local<MessageCursor<CombatantDied>>) {
    let died: Vec<CombatantDied> = cursor
        .read(world.resource::<Messages<CombatantDied>>())
        .copied()
        .collect();
    if !is_authority(world) {
        return;
    }
    let config = world.resource::<PvpRulesConfig>().clone();
    let timestep = world.resource::<Time<Fixed>>().timestep();
    let size = *world.resource::<CharacterSize>();
    for death in died {
        let Some(killer) = death.killer.filter(|killer| *killer != death.victim) else {
            continue;
        };
        let killer_faction = world.get::<CombatFaction>(killer).copied();
        if !reveals_killer(death.faction, killer_faction) {
            continue;
        }
        let Some(at) = world
            .get::<Transform>(killer)
            .map(|transform| size.feet(transform.translation))
        else {
            continue;
        };
        let number = {
            let mut count = world.resource_mut::<RevealCount>();
            count.0 += 1;
            count.0
        };
        world.spawn((
            Name::new(format!("reveal_{number}")),
            NetPose::at(at),
            Transform::from_translation(at),
            NetZoneWide,
            MapMarker {
                kind: MarkerKind::KillReveal,
            },
            KillReveal {
                killer,
                ticks_left: ticks_from_seconds(config.reveal_seconds, timestep).max(1),
            },
        ));
    }
}

fn follow_and_age_reveals(world: &mut World) {
    if !is_authority(world) {
        return;
    }
    let follow = world.resource::<PvpRulesConfig>().follow_killer;
    let size = *world.resource::<CharacterSize>();
    let mut query = world.query_filtered::<(Entity, &Name, &KillReveal), (
        Without<RetiredEntity>,
        Without<RemoveNetEntity>,
    )>();
    let mut reveals: Vec<(String, Entity, KillReveal)> = query
        .iter(world)
        .map(|(entity, name, reveal)| (name.to_string(), entity, *reveal))
        .collect();
    reveals.sort_by(|a, b| a.0.cmp(&b.0));
    for (_, entity, mut reveal) in reveals {
        if reveal.ticks_left <= 1 {
            world.entity_mut(entity).insert(RemoveNetEntity);
            continue;
        }
        reveal.ticks_left -= 1;
        world.entity_mut(entity).insert(reveal);
        if !follow || world.get::<RetiredEntity>(reveal.killer).is_some() {
            continue;
        }
        let killer_at = world
            .get::<Transform>(reveal.killer)
            .map(|transform| size.feet(transform.translation));
        if let Some(at) = killer_at
            && world.get::<NetPose>(entity).map(|pose| pose.translation) != Some(at)
        {
            world.entity_mut(entity).insert(NetPose::at(at));
        }
    }
}

/// The names of every kill reveal this machine has had (see the module docs).
#[derive(Resource, Default, Debug)]
struct SeenKillReveals(std::collections::BTreeSet<String>);

/// Live map marks (not retired, not being removed).
type LiveMarks<'w, 's> = Query<
    'w,
    's,
    (&'static Name, &'static MapMarker),
    (Without<RetiredEntity>, Without<RemoveNetEntity>),
>;

fn remember_seen_reveals(reveals: LiveMarks, mut seen: ResMut<SeenKillReveals>) {
    for (name, marker) in &reveals {
        if marker.kind == MarkerKind::KillReveal && !seen.0.contains(name.as_str()) {
            seen.0.insert(name.as_str().to_string());
        }
    }
}

/// `assert.kill_reveals_seen <count>`.
fn assert_seen_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let seen = world.resource::<SeenKillReveals>().0.len();
    if seen == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{seen} different kill reveals were seen so far, expected {expected}"
        )))
    }
}

/// `assert.kill_reveals <count>`.
fn assert_reveals_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: usize = args.parse(0, "count")?;
    let mut markers =
        world.query_filtered::<&MapMarker, (Without<RetiredEntity>, Without<RemoveNetEntity>)>();
    let found = markers
        .iter(world)
        .filter(|marker| marker.kind == MarkerKind::KillReveal)
        .count();
    if found == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{found} kill reveals are seen, expected {expected}"
        )))
    }
}
