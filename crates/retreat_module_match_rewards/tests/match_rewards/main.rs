//! The match rewards module alone: matches end by a written `MatchEnded` (as the match module would)
//! with a `Scoreboard` on a match entity, the platform is the contract's `RecordingPlatform`, and
//! player ids are set as the engine's server would after the platform's identity check. Over the
//! network and with the real website it is checked in a game that selects it (Retreat-Arena's
//! `scripts/platform/end_to_end.mjs`).

use bevy::prelude::*;
use retreat_engine_api::{
    CommandRegistry, NetPlayerIds, PlatformCall, PlatformItemType, PlatformLink, RecordingPlatform,
    run_command_line,
};
use retreat_gameplay_api::{MatchEnded, PlayerId, ScoreEntry, Scoreboard};
use retreat_module_match_rewards::{
    MatchReward, MatchRewardRecipients, MatchRewardsConfig, MatchRewardsLog,
    MatchRewardsModulePlugin, grant_idempotency_key, recipients_of, reward_is_due,
};

fn item(type_key: &str) -> PlatformItemType {
    PlatformItemType {
        type_key: type_key.to_string(),
        name: type_key.to_string(),
        tradable: true,
    }
}

fn reward(type_key: &str, recipients: MatchRewardRecipients, min_players: u32) -> MatchReward {
    MatchReward {
        type_key: type_key.to_string(),
        recipients,
        min_players,
    }
}

fn app(config: MatchRewardsConfig) -> App {
    let mut app = App::new();
    app.add_plugins(MinimalPlugins)
        .init_resource::<CommandRegistry>()
        .insert_resource(config)
        .add_plugins(MatchRewardsModulePlugin);
    app
}

fn champion_config() -> MatchRewardsConfig {
    MatchRewardsConfig {
        item_types: vec![item("champion")],
        schema_version: 3,
        rewards: vec![reward("champion", MatchRewardRecipients::Winner, 1)],
    }
}

/// Links `app` to a recording platform (what the engine does on a server with RETREAT_PLATFORM_URL)
/// and gives players 1..=`players` platform ids `p_<n>` and a scoreboard where player 1 leads.
fn link(app: &mut App, players: u32) -> RecordingPlatform {
    let platform = RecordingPlatform::default();
    app.insert_resource(PlatformLink::new(platform.clone(), "run-7"));
    let mut scoreboard = Scoreboard::default();
    for player in 1..=players {
        app.world_mut()
            .resource_mut::<NetPlayerIds>()
            .0
            .insert(player, format!("p_{player}"));
        scoreboard.entry_mut(PlayerId(player)).points = (10 - player) as i32;
    }
    app.world_mut().spawn(scoreboard);
    platform
}

fn tick(app: &mut App) {
    app.world_mut().run_schedule(FixedUpdate);
}

fn end_match(app: &mut App, winner: Option<u32>) {
    app.world_mut().write_message(MatchEnded {
        winner: winner.map(PlayerId),
    });
    tick(app);
}

fn calls(platform: &RecordingPlatform) -> Vec<PlatformCall> {
    platform.calls.lock().unwrap().clone()
}

fn grant(type_key: &str, n: u32, player: &str) -> PlatformCall {
    PlatformCall::GrantItem {
        player_id: player.to_string(),
        type_key: type_key.to_string(),
        idempotency_key: grant_idempotency_key("run-7", n, type_key, player),
        attributes: None,
    }
}

#[test]
fn an_unlinked_game_sends_nothing() {
    let mut app = app(champion_config());
    tick(&mut app);
    end_match(&mut app, Some(1));
    assert_eq!(
        *app.world().resource::<MatchRewardsLog>(),
        MatchRewardsLog::default()
    );
}

#[test]
fn a_linked_server_declares_the_items_once_then_grants_the_winner_with_a_key_per_match() {
    let mut app = app(champion_config());
    let platform = link(&mut app, 1);
    tick(&mut app);
    tick(&mut app);
    end_match(&mut app, Some(1));
    end_match(&mut app, None);
    end_match(&mut app, Some(1));
    let declare = PlatformCall::DeclareItemTypes {
        schema_version: 3,
        types: vec![item("champion")],
    };
    assert_eq!(
        calls(&platform),
        vec![
            declare,
            grant("champion", 1, "p_1"),
            grant("champion", 3, "p_1")
        ],
        "declared once and first; a draw has no winner"
    );
    assert_eq!(
        grant_idempotency_key("run-7", 3, "champion", "p_a"),
        "run-7/match-3/champion/p_a"
    );
    run_command_line(app.world_mut(), "assert.match_rewards_granted 2").unwrap();
    let short = run_command_line(app.world_mut(), "assert.match_rewards_granted 3").unwrap_err();
    assert!(short.to_string().contains("2 rewards granted"), "{short}");
}

#[test]
fn rewards_go_to_the_configured_recipients_only_when_enough_players_played() {
    let config = MatchRewardsConfig {
        item_types: vec![item("medal"), item("ticket")],
        schema_version: 1,
        rewards: vec![
            reward("medal", MatchRewardRecipients::TopPlayers(2), 3),
            reward("ticket", MatchRewardRecipients::EveryPlayer, 4),
        ],
    };
    let mut app = app(config);
    let platform = link(&mut app, 3);
    end_match(&mut app, Some(1));
    let grants: Vec<_> = calls(&platform)
        .into_iter()
        .filter(|call| matches!(call, PlatformCall::GrantItem { .. }))
        .collect();
    assert_eq!(
        grants,
        vec![grant("medal", 1, "p_1"), grant("medal", 1, "p_2")],
        "the top two of three get the medal; the ticket needs four players"
    );
}

#[test]
fn a_recipient_without_a_platform_player_id_gets_nothing() {
    let mut app = app(champion_config());
    let platform = link(&mut app, 1);
    end_match(&mut app, Some(4));
    assert!(
        calls(&platform)
            .iter()
            .all(|call| !matches!(call, PlatformCall::GrantItem { .. }))
    );
    assert_eq!(
        app.world().resource::<MatchRewardsLog>().grants_submitted,
        0
    );
}

#[test]
fn the_pure_rules_pick_recipients_and_due_rewards() {
    let standings: Vec<ScoreEntry> = [3, 1, 2].map(|p| ScoreEntry::new(PlayerId(p))).to_vec();
    let of = |recipients| recipients_of(&reward("x", recipients, 1), Some(PlayerId(3)), &standings);
    assert_eq!(of(MatchRewardRecipients::Winner), vec![PlayerId(3)]);
    assert_eq!(
        recipients_of(
            &reward("x", MatchRewardRecipients::Winner, 1),
            None,
            &standings
        ),
        vec![],
        "a draw has no winner"
    );
    assert_eq!(
        of(MatchRewardRecipients::TopPlayers(2)),
        vec![PlayerId(3), PlayerId(1)]
    );
    assert_eq!(of(MatchRewardRecipients::TopPlayers(9)).len(), 3);
    assert_eq!(of(MatchRewardRecipients::EveryPlayer).len(), 3);
    assert!(reward_is_due(
        &reward("x", MatchRewardRecipients::Winner, 2),
        2
    ));
    assert!(!reward_is_due(
        &reward("x", MatchRewardRecipients::Winner, 2),
        1
    ));
}
