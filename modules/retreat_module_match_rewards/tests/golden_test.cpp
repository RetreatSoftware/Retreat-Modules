// The match rewards against the Rust build: `migration/reference/arena_rules.json` (`match_rewards`, which refers to
// the matches of `scoreboard` for their standings and winner, and `idempotency_key`).
#include <gtest/gtest.h>

#include <charconv>
#include <optional>
#include <string>
#include <vector>

#include "reference_golden.hpp"
#include "retreat_module_match_rewards/module.hpp"

namespace retreat::modules_match_rewards {
namespace {

using golden::Json;

MatchRewardRecipients recipients_named(const std::string& name) {
    if (name == "winner") {
        return MatchRewardRecipients::winner();
    }
    if (name == "everyone") {
        return MatchRewardRecipients::every_player();
    }
    std::uint32_t count = 0;
    const char* const digits = name.data() + name.find('_') + 1;
    EXPECT_EQ(std::from_chars(digits, name.data() + name.size(), count).ec, std::errc{}) << name;
    return MatchRewardRecipients::top_players(count);
}

TEST(MatchRewardsGolden, TheDueRewardsAndRecipientsMatchRust) {
    const Json reference = golden::load("arena_rules.json");
    ASSERT_EQ(reference.at("match_rewards").size(), 120U);
    for (const Json& row : reference.at("match_rewards")) {
        const Json& match = reference.at("scoreboard").at(row.at("match_case").get<std::size_t>());
        std::vector<gameplay_api::ScoreEntry> standings;
        for (const Json& entry : match.at("standings")) {
            standings.push_back({.player = {entry[0].get<std::uint32_t>()},
                                 .points = entry[1].get<std::int32_t>(),
                                 .kills = entry[2].get<std::uint32_t>(),
                                 .deaths = entry[3].get<std::uint32_t>()});
        }
        std::optional<gameplay_api::PlayerId> winner;
        if (!match.at("winner").is_null()) {
            winner = gameplay_api::PlayerId{match.at("winner").get<std::uint32_t>()};
        }
        const MatchReward reward{.type_key = "trophy",
                                 .recipients = recipients_named(row.at("recipients_rule").get<std::string>()),
                                 .min_players = row.at("min_players").get<std::uint32_t>()};
        EXPECT_EQ(reward_is_due(reward, standings.size()), row.at("due").get<bool>()) << row.dump();
        Json ids = Json::array();
        for (const auto& player : recipients_of(reward, winner, standings)) {
            ids.push_back(player.value);
        }
        EXPECT_EQ(ids, row.at("recipients")) << row.dump();
    }
}

TEST(MatchRewardsGolden, TheIdempotencyKeyMatchesRust) {
    const Json reference = golden::load("arena_rules.json");
    const Json& key = reference.at("idempotency_key");
    const Json& args = key.at("args");
    EXPECT_EQ(grant_idempotency_key(args[0].get<std::string>(), args[1].get<std::uint32_t>(),
                                    args[2].get<std::string>(), args[3].get<std::string>()),
              key.at("key").get<std::string>());
}

}  // namespace
}  // namespace retreat::modules_match_rewards
