// Match rewards module: when a match ends, players obtain platform items (owned on the website) through the
// engine's platform adapter. What is granted, to whom and from how many players is MatchRewardsConfig; only a server
// linked to the platform acts. Idempotency key: `<run id>/match-<n>/<type key>/<player id>`.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "retreat_engine_api/app.hpp"
#include "retreat_engine_api/platform_link.hpp"
#include "retreat_gameplay_api/score.hpp"

namespace retreat::modules_match_rewards {

// Who gets a reward.
struct MatchRewardRecipients {
    enum class Kind : std::uint8_t {
        Winner,       // the match's winner; a draw gives nothing
        TopPlayers,   // the first `count` players of the standings
        EveryPlayer,  // every player on the scoreboard when the match ended
    };
    Kind kind = Kind::Winner;
    std::uint32_t count = 0;

    [[nodiscard]] static MatchRewardRecipients winner() {
        return {};
    }
    [[nodiscard]] static MatchRewardRecipients top_players(std::uint32_t count) {
        return {.kind = Kind::TopPlayers, .count = count};
    }
    [[nodiscard]] static MatchRewardRecipients every_player() {
        return {.kind = Kind::EveryPlayer, .count = 0};
    }
};

struct MatchReward {
    std::string type_key{};  // declare it in MatchRewardsConfig::item_types
    MatchRewardRecipients recipients{};
    std::uint32_t min_players = 1;  // due only with at least this many players on the scoreboard
};

// What a game grants; insert before install_match_rewards to change it. The default is a generic example.
struct MatchRewardsConfig {
    // Declared on the platform at start; raise schema_version when a type's name or tradability changes.
    std::vector<engine_api::PlatformItemType> item_types{
        {.type_key = "match_winner_token", .name = "Match Winner Token", .tradable = true}};
    std::uint32_t schema_version = 1;
    // Checked in this order at each match end.
    std::vector<MatchReward> rewards{{.type_key = "match_winner_token"}};
};

// What this run has done (a resource).
struct MatchRewardsLog {
    bool declared = false;
    std::uint32_t matches_ended = 0;  // draws included
    std::uint32_t grants_submitted = 0;
    [[nodiscard]] bool operator==(const MatchRewardsLog&) const = default;
};

[[nodiscard]] std::string grant_idempotency_key(std::string_view run_id, std::uint32_t match_number,
                                                std::string_view type_key, std::string_view player_id);
[[nodiscard]] bool reward_is_due(const MatchReward& reward, std::size_t players);
[[nodiscard]] std::vector<gameplay_api::PlayerId> recipients_of(const MatchReward& reward,
                                                                std::optional<gameplay_api::PlayerId> winner,
                                                                const std::vector<gameplay_api::ScoreEntry>& standings);

void install_match_rewards(engine_api::App& app);

}  // namespace retreat::modules_match_rewards
