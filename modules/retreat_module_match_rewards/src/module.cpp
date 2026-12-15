#include "retreat_module_match_rewards/module.hpp"

#include <algorithm>
#include <expected>
#include <iostream>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_gameplay_api/contract.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_gameplay_api/schedule.hpp"

namespace retreat::modules_match_rewards {

namespace {

using engine_api::World;

void declare_item_types(World& world) {
    const auto& link = world.resource<engine_api::PlatformLink>();
    auto& log = world.resource<MatchRewardsLog>();
    if (log.declared || !link.is_linked()) {
        return;
    }
    const auto& config = world.resource<MatchRewardsConfig>();
    if (!config.item_types.empty()) {
        link.submit(engine_api::DeclareItemTypes{.schema_version = config.schema_version, .types = config.item_types});
    }
    log.declared = true;
}

[[nodiscard]] std::vector<gameplay_api::ScoreEntry> current_standings(World& world) {
    std::vector<gameplay_api::ScoreEntry> standings;
    bool found = false;
    world.for_each_named_in_name_order<gameplay_api::Scoreboard>(
        [&](engine_api::Entity, const gameplay_api::Scoreboard& board) {
            if (!found) {
                standings = board.standings();
                found = true;
            }
        });
    return standings;
}

void grant_rewards(World& world) {
    const auto ended = gameplay_api::read_messages<gameplay_api::MatchEnded>(world);
    const auto& link = world.resource<engine_api::PlatformLink>();
    if (ended.empty() || !link.is_linked()) {
        return;
    }
    const auto& config = world.resource<MatchRewardsConfig>();
    const auto* players = world.try_resource<engine_api::NetPlayerIds>();
    auto& log = world.resource<MatchRewardsLog>();
    for (const gameplay_api::MatchEnded& end : ended) {
        ++log.matches_ended;
        const std::vector<gameplay_api::ScoreEntry> standings = current_standings(world);
        for (const MatchReward& reward : config.rewards) {
            if (!reward_is_due(reward, standings.size())) {
                continue;
            }
            for (const gameplay_api::PlayerId player : recipients_of(reward, end.winner, standings)) {
                const auto player_id =
                    players != nullptr ? players->player_of(player.value) : std::optional<std::string_view>{};
                if (!player_id.has_value()) {
                    std::cerr << "match_rewards: player " << player.value << " has no platform player id; `"
                              << reward.type_key << "` not granted\n";
                    continue;
                }
                link.submit(engine_api::GrantItem{.player_id = std::string(*player_id),
                                                  .type_key = reward.type_key,
                                                  .idempotency_key = grant_idempotency_key(
                                                      link.run_id, log.matches_ended, reward.type_key, *player_id),
                                                  .attributes = std::nullopt});
                ++log.grants_submitted;
                std::cerr << "match_rewards: match " << log.matches_ended << ": granting `" << reward.type_key
                          << "` to " << *player_id << '\n';
            }
        }
    }
}

engine_api::CommandResult assert_granted_command(World& world, const engine_api::CommandArgs& args) {
    if (const auto expected = args.expect_count(1); !expected) {
        return std::unexpected(expected.error());
    }
    const auto least = args.parse<std::uint32_t>(0, "at least");
    if (!least) {
        return std::unexpected(least.error());
    }
    const std::uint32_t granted = world.resource<MatchRewardsLog>().grants_submitted;
    if (granted < *least) {
        return std::unexpected(args.failure(
            std::to_string(granted) + " rewards granted in this run, expected at least " + std::to_string(*least)));
    }
    return engine_api::CommandOutcome::proceed();
}

}  // namespace

std::string grant_idempotency_key(std::string_view run_id, std::uint32_t match_number, std::string_view type_key,
                                  std::string_view player_id) {
    return std::string(run_id) + "/match-" + std::to_string(match_number) + "/" + std::string(type_key) + "/" +
           std::string(player_id);
}

bool reward_is_due(const MatchReward& reward, std::size_t players) {
    return players >= reward.min_players;
}

std::vector<gameplay_api::PlayerId> recipients_of(const MatchReward& reward,
                                                  std::optional<gameplay_api::PlayerId> winner,
                                                  const std::vector<gameplay_api::ScoreEntry>& standings) {
    std::vector<gameplay_api::PlayerId> players;
    if (reward.recipients.kind == MatchRewardRecipients::Kind::Winner) {
        if (winner.has_value()) {
            players.push_back(*winner);
        }
        return players;
    }
    const std::size_t count = reward.recipients.kind == MatchRewardRecipients::Kind::TopPlayers
                                  ? std::min<std::size_t>(reward.recipients.count, standings.size())
                                  : standings.size();
    for (std::size_t index = 0; index < count; ++index) {
        players.push_back(standings[index].player);
    }
    return players;
}

void install_match_rewards(engine_api::App& app) {
    gameplay_api::add_gameplay_contract(app);
    engine_api::add_platform_contract(app);
    app.world().init_resource<MatchRewardsConfig>();
    app.world().init_resource<MatchRewardsLog>();
    engine_api::register_command(app, "assert.match_rewards_granted", "assert.match_rewards_granted <at least>",
                                 &assert_granted_command);
    const std::string after_match(gameplay_api::gameplay_match_set);
    app.add_system(engine_api::Schedule::FixedUpdate,
                   engine_api::system_desc("match_rewards.declare", &declare_item_types, {after_match}));
    app.add_system(engine_api::Schedule::FixedUpdate, engine_api::system_desc("match_rewards.grant", &grant_rewards,
                                                                              {after_match, "match_rewards.declare"}));
}

}  // namespace retreat::modules_match_rewards
