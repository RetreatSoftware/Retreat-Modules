#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retreat_engine_api/command_registry.hpp"
#include "retreat_engine_api/net.hpp"
#include "retreat_gameplay_api/match_state.hpp"
#include "retreat_gameplay_api/messages.hpp"
#include "retreat_module_match_rewards/module.hpp"

// Replaces the Rust tests of crates/retreat_module_match_rewards/tests: matches end by a written MatchEnded with a
// Scoreboard on a match entity, and the platform is the contract's RecordingPlatform.
namespace retreat::modules_match_rewards {
namespace {

using engine_api::PlatformCall;
using gameplay_api::PlayerId;

engine_api::PlatformItemType item(const std::string& key) {
    return {.type_key = key, .name = key, .tradable = true};
}

PlatformCall grant(const std::string& key, std::uint32_t match, const std::string& player) {
    return engine_api::GrantItem{.player_id = player,
                                 .type_key = key,
                                 .idempotency_key = grant_idempotency_key("run-7", match, key, player),
                                 .attributes = std::nullopt};
}

MatchRewardsConfig champion_config() {
    return {.item_types = {item("champion")},
            .schema_version = 3,
            .rewards = {{.type_key = "champion", .recipients = MatchRewardRecipients::winner(), .min_players = 1}}};
}

struct Harness {
    engine_api::App app;

    engine_api::World& world() {
        return app.world();
    }
    // Empty on success, else the error text.
    std::string run(const std::string& line) {
        const auto result = engine_api::run_command_line(world(), line);
        return result.has_value() ? std::string() : result.error().message;
    }

    engine_api::RecordingPlatform* platform = nullptr;

    explicit Harness(const MatchRewardsConfig& config) {
        world().insert_resource<MatchRewardsConfig>(config);
        install_match_rewards(app);
        EXPECT_TRUE(app.finish().has_value());
    }
    // What the engine does on a server with a platform; players 1..=count get ids `p_<n>`, player 1 leading.
    void link(std::uint32_t count) {
        auto recording = std::make_unique<engine_api::RecordingPlatform>();
        platform = recording.get();
        auto& link = world().resource<engine_api::PlatformLink>();
        link.backend = std::move(recording);
        link.run_id = "run-7";
        gameplay_api::Scoreboard board;
        for (std::uint32_t player = 1; player <= count; ++player) {
            world().resource<engine_api::NetPlayerIds>().by_client[player] = "p_" + std::to_string(player);
            board.entry_mut(PlayerId{.value = player}).points = static_cast<std::int32_t>(10 - player);
        }
        const auto match = world().spawn_named(gameplay_api::match_entity_name);
        world().add<gameplay_api::Scoreboard>(match.value_or(engine_api::Entity{}), board);
    }
    void tick() {
        app.run_schedule(engine_api::Schedule::FixedUpdate);
        app.run_schedule(engine_api::Schedule::FixedLast);
    }
    void end_match(std::optional<std::uint32_t> winner) {
        gameplay_api::MatchEnded ended;
        if (winner.has_value()) {
            ended.winner = PlayerId{.value = *winner};
        }
        gameplay_api::write_message(world(), ended);
        tick();
    }
    std::vector<PlatformCall> grants() {
        std::vector<PlatformCall> found;
        for (const PlatformCall& call : platform->calls) {
            if (std::holds_alternative<engine_api::GrantItem>(call)) {
                found.push_back(call);
            }
        }
        return found;
    }
};

TEST(MatchRewards, AnUnlinkedGameSendsNothing) {
    Harness game(champion_config());
    game.tick();
    game.end_match(1);
    EXPECT_EQ(game.world().resource<MatchRewardsLog>(), MatchRewardsLog{});
}

TEST(MatchRewards, ALinkedServerDeclaresTheItemsOnceThenGrantsTheWinnerWithAKeyPerMatch) {
    Harness game(champion_config());
    game.link(1);
    game.tick();
    game.tick();
    game.end_match(1);
    game.end_match(std::nullopt);
    game.end_match(1);
    const std::vector<PlatformCall> expected{
        engine_api::DeclareItemTypes{.schema_version = 3, .types = {item("champion")}}, grant("champion", 1, "p_1"),
        grant("champion", 3, "p_1")};
    EXPECT_EQ(game.platform->calls, expected) << "declared once and first; a draw has no winner";
    EXPECT_EQ(grant_idempotency_key("run-7", 3, "champion", "p_a"), "run-7/match-3/champion/p_a");
    EXPECT_EQ(game.run("assert.match_rewards_granted 2"), "");
    EXPECT_NE(game.run("assert.match_rewards_granted 3").find("2 rewards granted"), std::string::npos);
}

TEST(MatchRewards, RewardsGoToTheConfiguredRecipientsOnlyWhenEnoughPlayersPlayed) {
    Harness game(
        {.item_types = {item("medal"), item("ticket")},
         .schema_version = 1,
         .rewards = {{.type_key = "medal", .recipients = MatchRewardRecipients::top_players(2), .min_players = 3},
                     {.type_key = "ticket", .recipients = MatchRewardRecipients::every_player(), .min_players = 4}}});
    game.link(3);
    game.end_match(1);
    const std::vector<PlatformCall> expected{grant("medal", 1, "p_1"), grant("medal", 1, "p_2")};
    EXPECT_EQ(game.grants(), expected) << "the top two of three get the medal; the ticket needs four players";
}

TEST(MatchRewards, ARecipientWithoutAPlatformPlayerIdGetsNothing) {
    Harness game(champion_config());
    game.link(1);
    game.end_match(4);
    EXPECT_TRUE(game.grants().empty());
    EXPECT_EQ(game.world().resource<MatchRewardsLog>().grants_submitted, 0U);
}

TEST(MatchRewards, ThePureRulesPickRecipientsAndDueRewards) {
    std::vector<gameplay_api::ScoreEntry> standings(3);
    standings[0].player = {.value = 3};
    standings[1].player = {.value = 1};
    standings[2].player = {.value = 2};
    const auto reward = [](MatchRewardRecipients recipients, std::uint32_t min_players) {
        return MatchReward{.type_key = "x", .recipients = recipients, .min_players = min_players};
    };
    const PlayerId three{.value = 3};
    const auto of = [&](MatchRewardRecipients recipients) {
        return recipients_of(reward(recipients, 1), three, standings);
    };
    EXPECT_EQ(of(MatchRewardRecipients::winner()), std::vector<PlayerId>{three});
    EXPECT_TRUE(recipients_of(reward(MatchRewardRecipients::winner(), 1), std::nullopt, standings).empty())
        << "a draw has no winner";
    EXPECT_EQ(of(MatchRewardRecipients::top_players(2)), (std::vector<PlayerId>{three, PlayerId{.value = 1}}));
    EXPECT_EQ(of(MatchRewardRecipients::top_players(9)).size(), 3U);
    EXPECT_EQ(of(MatchRewardRecipients::every_player()).size(), 3U);
    EXPECT_TRUE(reward_is_due(reward(MatchRewardRecipients::winner(), 2), 2));
    EXPECT_FALSE(reward_is_due(reward(MatchRewardRecipients::winner(), 2), 1));
}

}  // namespace
}  // namespace retreat::modules_match_rewards
