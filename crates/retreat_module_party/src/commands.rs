//! `party.*` requests (the crawler's routing rule) and the assertions.

use bevy::prelude::*;
use retreat_engine_api::{CommandArgs, CommandOutcome, CommandResult, NetLocalClient};
use retreat_gameplay_api::{
    CharacterId, PlayingCharacter, SoloPlayer, actor, local_player_id, named_entity, playing_body,
    playing_character_named, refused, route_request, ticks_from_seconds,
};

use crate::sync::PanelWanted;
use crate::{PartyBook, PartyConfig, PartyView, party_view_name};

/// The character the command acts for, or the answer to give when there is none.
fn requester(world: &mut World, args: &CommandArgs) -> Result<PlayingCharacter, CommandResult> {
    let player = actor(world, args).map_err(Err)?;
    match playing_body(world, player) {
        Some((_, playing)) => Ok(playing),
        None => Err(refused(world, args, "you are not playing a character")),
    }
}

/// Shows `result`'s refusal to `character` (its view's notice), or clears the notice.
fn answer(world: &mut World, character: &CharacterId, result: Result<(), String>) -> CommandResult {
    let text = result.err().unwrap_or_default();
    if let Some(entity) = named_entity(world, &party_view_name(character))
        && let Some(mut view) = world.get_mut::<PartyView>(entity)
    {
        if !text.is_empty() {
            view.notice_serial += 1;
        }
        if view.notice != text {
            view.notice = text.clone();
        }
    }
    // Before its view exists (the first tick), the notice has nowhere to go; nothing else to do.
    Ok(CommandOutcome::Continue)
}

/// `party.invite <name>`.
pub(crate) fn invite_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let name: String = args.parse(0, "name")?;
    if !route_request(world, format!("party.invite {name}")) {
        return Ok(CommandOutcome::Continue);
    }
    let inviter = match requester(world, args) {
        Ok(playing) => playing,
        Err(answer) => return answer,
    };
    let result = match playing_character_named(world, &name) {
        None => Err(format!("nobody called {name} is playing")),
        Some((_, invitee)) => {
            let config = world.resource::<PartyConfig>().clone();
            let timestep = world.resource::<Time<Fixed>>().timestep();
            let ticks = ticks_from_seconds(config.invite_seconds, timestep).max(1);
            world.resource_mut::<PartyBook>().invite(
                &inviter.id,
                &invitee.id,
                config.max_members,
                ticks,
            )
        }
    };
    answer(world, &inviter.id, result)
}

/// `party.accept`.
pub(crate) fn accept_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "party.accept".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let playing = match requester(world, args) {
        Ok(playing) => playing,
        Err(answer) => return answer,
    };
    let max = world.resource::<PartyConfig>().max_members;
    let result = world
        .resource_mut::<PartyBook>()
        .accept(&playing.id, max)
        .map(|_| ());
    answer(world, &playing.id, result)
}

/// `party.decline`.
pub(crate) fn decline_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "party.decline".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let playing = match requester(world, args) {
        Ok(playing) => playing,
        Err(answer) => return answer,
    };
    let result = world.resource_mut::<PartyBook>().decline(&playing.id);
    answer(world, &playing.id, result)
}

/// `party.leave`.
pub(crate) fn leave_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    if !route_request(world, "party.leave".to_string()) {
        return Ok(CommandOutcome::Continue);
    }
    let playing = match requester(world, args) {
        Ok(playing) => playing,
        Err(answer) => return answer,
    };
    let result = world.resource_mut::<PartyBook>().leave(&playing.id);
    answer(world, &playing.id, result)
}

/// `party.kick <name>`.
pub(crate) fn kick_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let name: String = args.parse(0, "name")?;
    if !route_request(world, format!("party.kick {name}")) {
        return Ok(CommandOutcome::Continue);
    }
    let leader = match requester(world, args) {
        Ok(playing) => playing,
        Err(answer) => return answer,
    };
    let result = match playing_character_named(world, &name) {
        None => Err(format!("nobody called {name} is playing")),
        Some((_, member)) => world
            .resource_mut::<PartyBook>()
            .kick(&leader.id, &member.id),
    };
    answer(world, &leader.id, result)
}

/// `party.toggle` (key `G`): shows or hides this machine's "Party" panel.
pub(crate) fn toggle_command(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(0)?;
    let mut wanted = world.resource_mut::<PanelWanted>();
    wanted.0 = !wanted.0;
    Ok(CommandOutcome::Continue)
}

/// This machine's player's party view.
pub(crate) fn own_view(world: &mut World) -> Option<PartyView> {
    let player = local_player_id(
        *world.resource::<NetLocalClient>(),
        *world.resource::<SoloPlayer>(),
    )?;
    let (_, playing) = playing_body(world, player)?;
    let entity = named_entity(world, &party_view_name(&playing.id))?;
    world.get::<PartyView>(entity).cloned()
}

fn view_or_fail(
    world: &mut World,
    args: &CommandArgs,
) -> Result<PartyView, retreat_engine_api::CommandError> {
    own_view(world).ok_or_else(|| {
        args.failure("this machine's player has no party view (not playing, or not yet sent)")
    })
}

/// `assert.party_members <names...|nobody>`: the members, leader first (names compared ignoring
/// case).
pub(crate) fn assert_members(world: &mut World, args: &CommandArgs) -> CommandResult {
    let expected = args.rest(0);
    if expected.is_empty() {
        return Err(args.failure("expected the member names, or `nobody`"));
    }
    let view = view_or_fail(world, args)?;
    let expected: Vec<String> = if expected == ["nobody"] {
        Vec::new()
    } else {
        expected.iter().map(|name| name.to_lowercase()).collect()
    };
    let actual: Vec<String> = view
        .members
        .iter()
        .map(|name| name.to_lowercase())
        .collect();
    if actual == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the party is [{}], expected [{}]",
            view.members.join(", "),
            expected.join(", ")
        )))
    }
}

/// `assert.party_invited <name|nobody>`.
pub(crate) fn assert_invited(world: &mut World, args: &CommandArgs) -> CommandResult {
    args.expect_count(1)?;
    let expected: String = args.parse(0, "name")?;
    let view = view_or_fail(world, args)?;
    let expected = if expected == "nobody" {
        String::new()
    } else {
        expected
    };
    if view.invited_by.eq_ignore_ascii_case(&expected) {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "invited by `{}`, expected `{expected}`",
            view.invited_by
        )))
    }
}

/// `assert.party_notice <text...>`.
pub(crate) fn assert_notice(world: &mut World, args: &CommandArgs) -> CommandResult {
    let expected = args.rest(0).join(" ");
    let view = view_or_fail(world, args)?;
    if view.notice == expected {
        Ok(CommandOutcome::Continue)
    } else {
        Err(args.failure(format!(
            "the party notice is `{}`, expected `{expected}`",
            view.notice
        )))
    }
}
