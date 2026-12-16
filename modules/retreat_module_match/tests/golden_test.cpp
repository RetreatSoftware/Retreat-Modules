// Scoring against the Rust build: `migration/reference/arena_rules.json` (`points_per_kill`, `points_per_self_kill`,
// `scoreboard`).
#include <gtest/gtest.h>

#include <optional>
#include <vector>

#include "reference_golden.hpp"
#include "retreat_gameplay_api/damage.hpp"
#include "retreat_module_match/config.hpp"
#include "retreat_module_match/rules.hpp"

namespace retreat::modules_match {
namespace {

using golden::Json;

TEST(ScoreboardGolden, TheStandingsAndWinnersMatchRust) {
    const Json reference = golden::load("arena_rules.json");
    const MatchConfig config;
    EXPECT_EQ(config.points_per_kill, reference.at("points_per_kill").get<std::int32_t>());
    EXPECT_EQ(config.points_per_self_kill, reference.at("points_per_self_kill").get<std::int32_t>());
    ASSERT_EQ(reference.at("scoreboard").size(), 120U);
    for (const Json& match : reference.at("scoreboard")) {
        std::vector<gameplay_api::PlayerId> players;
        for (const Json& player : match.at("players")) {
            players.push_back({player.get<std::uint32_t>()});
        }
        gameplay_api::Scoreboard board = scoreboard_for(players);
        for (const Json& death : match.at("deaths_victim_killer")) {
            gameplay_api::PlayerDied died{.victim = {death[0].get<std::uint32_t>()},
                                          .killer = std::nullopt,
                                          .cause = gameplay_api::DamageCause::World};
            if (!death[1].is_null()) {
                died.killer = gameplay_api::PlayerId{death[1].get<std::uint32_t>()};
            }
            score_death(board, died, config);
        }
        Json standings = Json::array();
        for (const auto& entry : board.standings()) {
            standings.push_back(Json::array({entry.player.value, entry.points, entry.kills, entry.deaths}));
        }
        EXPECT_EQ(standings, match.at("standings")) << match.dump();
        const auto winner = board.winner();
        EXPECT_EQ(winner ? Json(winner->value) : Json(nullptr), match.at("winner")) << match.dump();
    }
}

}  // namespace
}  // namespace retreat::modules_match
