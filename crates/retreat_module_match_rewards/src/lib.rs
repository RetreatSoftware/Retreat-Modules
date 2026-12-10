//! Match rewards module (decided 2026-12-09, Retreat-Website build step 8; made fully data-driven the
//! same day by the user's rule "engine and module changes are generic capabilities, never for one
//! game"): when a match ends, players obtain **platform items** (items they own on the website, in
//! their inventory, and can list on the marketplace when the type is tradable). The game decides
//! *which* items, *when* and *to whom* in [`MatchRewardsConfig`]; the platform validates and records
//! every grant (FRAMEWORK.md §7). The module never touches balances and names no game.
//!
//! - Only a server linked to the platform acts (`PlatformLink::is_linked`, a server started with
//!   `RETREAT_PLATFORM_URL`; see the engine's "Platform adapter"). Anywhere else (single player, LAN,
//!   clients predicting the match) nothing is sent.
//! - Once linked, it declares [`MatchRewardsConfig::item_types`] (`PlatformCall::DeclareItemTypes`
//!   with `schema_version`) before anything else, once per run (none declared when the list is empty).
//! - **Trigger:** each [`MatchReward`] is given when a match ends (`MatchEnded`) with at least
//!   `min_players` players on the scoreboard ([`reward_is_due`]).
//! - **Recipients:** [`MatchRewardRecipients`]: the winner (a draw has none), the top `n` of the
//!   standings, or every player on the scoreboard ([`recipients_of`]).
//! - Each recipient gets one `type_key` item through `PlatformCall::GrantItem` to its **platform
//!   player id** (`NetPlayerIds`, from the platform's identity check; a player without one is skipped
//!   with a warning), with the idempotency key `<run id>/match-<n>/<type key>/<player id>`
//!   ([`grant_idempotency_key`]; `n` counts matches ended in this run), so a resend after a lost
//!   answer never grants twice.
//! - `assert.match_rewards_granted <at least>`: grants submitted in this run (a script waits for it).

use bevy::prelude::*;
use retreat_engine_api::{
    AppCommandExt, CommandArgs, CommandOutcome, CommandResult, NetPlayerIds, PlatformCall,
    PlatformItemType, PlatformLink, add_platform_contract,
};
use retreat_gameplay_api::{
    GameplaySystems, MatchEnded, PlayerId, ScoreEntry, Scoreboard, add_gameplay_contract,
};

/// Who obtains a reward when it is due.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum MatchRewardRecipients {
    /// The match's winner (`MatchEnded::winner`); a draw gives nothing.
    Winner,
    /// The first `n` players of the standings (most points, then fewest deaths, then lowest id).
    TopPlayers(u32),
    /// Every player on the scoreboard when the match ended.
    EveryPlayer,
}

/// One reward: which item, when and to whom.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MatchReward {
    /// The item type granted (declare it in [`MatchRewardsConfig::item_types`]).
    pub type_key: String,
    pub recipients: MatchRewardRecipients,
    /// The reward is due only when at least this many players were on the scoreboard.
    pub min_players: u32,
}

/// What a game gives for matches. A game sets it by inserting this resource before the plugin.
#[derive(Resource, Debug, Clone, PartialEq, Eq)]
pub struct MatchRewardsConfig {
    /// The item types declared on the platform at start.
    pub item_types: Vec<PlatformItemType>,
    /// The declaration's schema version (raise it when a type's name or tradability changes).
    pub schema_version: u32,
    /// Every reward, checked in this order at each match end.
    pub rewards: Vec<MatchReward>,
}

impl Default for MatchRewardsConfig {
    /// A generic example: a tradable "Match Winner Token" to the winner of every match.
    fn default() -> Self {
        Self {
            item_types: vec![PlatformItemType {
                type_key: "match_winner_token".to_string(),
                name: "Match Winner Token".to_string(),
                tradable: true,
            }],
            schema_version: 1,
            rewards: vec![MatchReward {
                type_key: "match_winner_token".to_string(),
                recipients: MatchRewardRecipients::Winner,
                min_players: 1,
            }],
        }
    }
}

/// What this run did (server only).
#[derive(Resource, Default, Debug, Clone, PartialEq, Eq)]
pub struct MatchRewardsLog {
    /// The item types were declared on the platform.
    pub declared: bool,
    /// Matches that ended in this run (draws included).
    pub matches_ended: u32,
    /// Grants submitted (one per reward and recipient).
    pub grants_submitted: u32,
}

/// Declares the item types and grants the rewards on a linked server.
pub struct MatchRewardsModulePlugin;

impl Plugin for MatchRewardsModulePlugin {
    fn build(&self, app: &mut App) {
        add_gameplay_contract(app);
        add_platform_contract(app);
        app.init_resource::<MatchRewardsConfig>()
            .init_resource::<MatchRewardsLog>()
            .add_systems(
                FixedUpdate,
                (declare_item_types, grant_rewards)
                    .chain()
                    .after(GameplaySystems::Match),
            )
            .register_command(
                "assert.match_rewards_granted",
                "assert.match_rewards_granted <at least>",
                assert_granted_command,
            );
    }
}

/// The idempotency key of the grant of `type_key` for match `match_number` of run `run_id` to
/// `player_id`. Pure.
pub fn grant_idempotency_key(
    run_id: &str,
    match_number: u32,
    type_key: &str,
    player_id: &str,
) -> String {
    format!("{run_id}/match-{match_number}/{type_key}/{player_id}")
}

/// Whether `reward` is given for a match that ended with `players` players on the scoreboard. Pure.
pub fn reward_is_due(reward: &MatchReward, players: usize) -> bool {
    players >= reward.min_players as usize
}

/// Who obtains `reward`, given the winner and the standings (best first). Pure.
pub fn recipients_of(
    reward: &MatchReward,
    winner: Option<PlayerId>,
    standings: &[ScoreEntry],
) -> Vec<PlayerId> {
    match reward.recipients {
        MatchRewardRecipients::Winner => winner.into_iter().collect(),
        MatchRewardRecipients::TopPlayers(n) => standings
            .iter()
            .take(n as usize)
            .map(|entry| entry.player)
            .collect(),
        MatchRewardRecipients::EveryPlayer => standings.iter().map(|entry| entry.player).collect(),
    }
}

fn declare_item_types(
    link: Res<PlatformLink>,
    config: Res<MatchRewardsConfig>,
    mut log: ResMut<MatchRewardsLog>,
) {
    if log.declared || !link.is_linked() {
        return;
    }
    if !config.item_types.is_empty() {
        link.submit(PlatformCall::DeclareItemTypes {
            schema_version: config.schema_version,
            types: config.item_types.clone(),
        });
    }
    log.declared = true;
}

fn grant_rewards(
    mut ended: MessageReader<MatchEnded>,
    link: Res<PlatformLink>,
    config: Res<MatchRewardsConfig>,
    scoreboards: Query<&Scoreboard>,
    players: Option<Res<NetPlayerIds>>,
    mut log: ResMut<MatchRewardsLog>,
) {
    for end in ended.read() {
        if !link.is_linked() {
            continue;
        }
        log.matches_ended += 1;
        let standings = scoreboards
            .iter()
            .next()
            .map(Scoreboard::standings)
            .unwrap_or_default();
        for reward in &config.rewards {
            if !reward_is_due(reward, standings.len()) {
                continue;
            }
            for player in recipients_of(reward, end.winner, &standings) {
                let Some(player_id) = players
                    .as_ref()
                    .and_then(|players| players.player_of(player.0))
                else {
                    warn!(
                        "match_rewards: player {} has no platform player id; `{}` not granted",
                        player.0, reward.type_key
                    );
                    continue;
                };
                link.submit(PlatformCall::GrantItem {
                    player_id: player_id.to_string(),
                    type_key: reward.type_key.clone(),
                    idempotency_key: grant_idempotency_key(
                        link.run_id(),
                        log.matches_ended,
                        &reward.type_key,
                        player_id,
                    ),
                    attributes: None,
                });
                log.grants_submitted += 1;
                info!(
                    "match_rewards: match {}: granting `{}` to {player_id}",
                    log.matches_ended, reward.type_key
                );
            }
        }
    }
}

fn assert_granted_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let least: u32 = args.parse(0, "at least")?;
    let granted = world.resource::<MatchRewardsLog>().grants_submitted;
    if granted >= least {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "{granted} rewards granted in this run, expected at least {least}"
        )))
    }
}
